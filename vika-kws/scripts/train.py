"""
Script huấn luyện mô hình Baseline KWS (DS-CNN) trên CPU (Milestone 7).
Sử dụng tập dữ liệu chuẩn hóa 1.0s đã phân chia Speaker-Disjoint:
- Đặc trưng đầu vào: Log-Mel Spectrogram (49 khung thời gian x 40 dải lọc Mel).
- Kiến trúc mạng: Depthwise Separable CNN (DS-CNN) siêu nhẹ (~5,300 tham số).
- Tập Test hoàn toàn được cách ly (Unseen) để bảo đảm tính khách quan.
- Tự động lưu checkpoint tốt nhất, xuất báo cáo huấn luyện và lịch sử epoch.
"""

import os
import sys
import json
import time
import yaml
import argparse
from typing import List, Dict, Any, Tuple

if sys.stdout:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if sys.stderr:
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if SRC_DIR not in sys.path:
    sys.path.insert(0, SRC_DIR)

import numpy as np
import torch
import torch.nn as nn
import torch.optim as optim
from torch.utils.data import Dataset, DataLoader

from vika_kws.audio import load_wav
from vika_kws.features import extract_features
from vika_kws.dataset import ManifestEntry, load_manifest
from vika_kws.model import DSCNNSmall, count_parameters


class KWSDataset(Dataset):
    """
    PyTorch Dataset nạp mẫu âm thanh và trích xuất ma trận Log-Mel Spectrogram.
    Hỗ trợ nạp trước vào RAM để huấn luyện siêu tốc trên CPU.
    """
    def __init__(self, entries: List[ManifestEntry], base_dir: str):
        self.samples = []
        for e in entries:
            full_path = os.path.join(base_dir, e.path)
            if not os.path.exists(full_path):
                continue
            audio, _ = load_wav(full_path, target_sr=16000)
            feat = extract_features(audio, sample_rate=16000)  # (49, 40)
            # Thêm chiều channel: (1, 49, 40)
            feat_tensor = torch.from_numpy(feat).unsqueeze(0).float()
            label_idx = 1 if e.label == "positive" else 0
            self.samples.append((feat_tensor, label_idx, e.speaker_id, e.phrase))

    def __len__(self) -> int:
        return len(self.samples)

    def __getitem__(self, idx: int) -> Tuple[torch.Tensor, int]:
        feat_tensor, label_idx, _, _ = self.samples[idx]
        return feat_tensor, label_idx


def compute_metrics(y_true: np.ndarray, y_pred: np.ndarray) -> Dict[str, float]:
    """Tính toán Accuracy, Precision, Recall và F1-Score cho bài toán KWS nhị phân."""
    tp = np.sum((y_true == 1) & (y_pred == 1))
    fp = np.sum((y_true == 0) & (y_pred == 1))
    fn = np.sum((y_true == 1) & (y_pred == 0))
    tn = np.sum((y_true == 0) & (y_pred == 0))

    acc = (tp + tn) / max(1, len(y_true))
    prec = tp / max(1, tp + fp)
    rec = tp / max(1, tp + fn)
    f1 = 2 * (prec * rec) / max(1e-6, prec + rec)

    return {
        "accuracy": float(acc),
        "precision": float(prec),
        "recall": float(rec),
        "f1": float(f1),
        "tp": int(tp),
        "fp": int(fp),
        "fn": int(fn),
        "tn": int(tn),
    }


def evaluate(model: nn.Module, data_loader: DataLoader, criterion: nn.Module) -> Tuple[float, Dict[str, float]]:
    """Đánh giá mô hình trên tập validation."""
    model.eval()
    total_loss = 0.0
    all_preds = []
    all_targets = []

    with torch.no_grad():
        for features, labels in data_loader:
            outputs = model(features)
            loss = criterion(outputs, labels)
            total_loss += loss.item() * len(labels)
            preds = torch.argmax(outputs, dim=1).numpy()
            all_preds.extend(preds)
            all_targets.extend(labels.numpy())

    avg_loss = total_loss / max(1, len(all_targets))
    metrics = compute_metrics(np.array(all_targets), np.array(all_preds))
    return avg_loss, metrics


def train_kws(
    train_manifest: str,
    val_manifest: str,
    base_dir: str,
    output_dir: str,
    epochs: int = 25,
    batch_size: int = 16,
    lr: float = 0.001,
    seed: int = 42,
) -> Dict[str, Any]:
    """Quy trình huấn luyện mô hình DS-CNN Baseline."""
    # Khóa seed ngẫu nhiên để tái lập kết quả 100%
    torch.manual_seed(seed)
    np.random.seed(seed)

    print("\n" + "=" * 65)
    print("      VIKA KWS — HUẤN LUYỆN MÔ HÌNH BASELINE DS-CNN (CPU)")
    print("=" * 65)
    print(f"[*] Cấu hình: Epochs={epochs}, BatchSize={batch_size}, LR={lr}, Seed={seed}")

    train_entries = load_manifest(train_manifest)
    val_entries = load_manifest(val_manifest)

    print(f"[*] Đang nạp dữ liệu và trích xuất đặc trưng Log-Mel vào bộ nhớ...")
    t0 = time.time()
    train_dataset = KWSDataset(train_entries, base_dir=base_dir)
    val_dataset = KWSDataset(val_entries, base_dir=base_dir)
    print(f"[+] Hoàn tất nạp dữ liệu trong {time.time() - t0:.2f}s: Train={len(train_dataset)} mẫu, Val={len(val_dataset)} mẫu.")

    train_loader = DataLoader(train_dataset, batch_size=batch_size, shuffle=True)
    val_loader = DataLoader(val_dataset, batch_size=batch_size, shuffle=False)

    # Khởi tạo mô hình DS-CNN 2 classes: 0=Negative, 1=Positive
    model = DSCNNSmall(
        num_classes=2,
        first_conv_filters=16,
        separable_conv_filters=32,
        dropout_rate=0.2,
    )
    param_count = count_parameters(model)
    model_size_kb = (param_count * 4) / 1024  # Kích thước float32 trên RAM
    int8_size_kb = param_count / 1024         # Kích thước lượng tử hóa int8

    print(f"[*] Kiến trúc: DS-CNN Small")
    print(f"[*] Tổng số tham số (Parameters): {param_count:,}")
    print(f"[*] Kích thước mô hình ước tính: {model_size_kb:.2f} KB (FP32) ➔ {int8_size_kb:.2f} KB (INT8)")

    criterion = nn.CrossEntropyLoss()
    optimizer = optim.Adam(model.parameters(), lr=lr, weight_decay=1e-4)
    scheduler = optim.lr_scheduler.ReduceLROnPlateau(optimizer, mode="max", factor=0.5, patience=3)

    history = []
    best_val_f1 = -1.0
    best_epoch = 0
    os.makedirs(output_dir, exist_ok=True)
    best_checkpoint_path = os.path.join(output_dir, "best_model.pt")

    print("\nBẮT ĐẦU VÒNG LẶP HUẤN LUYỆN:")
    print("-" * 75)
    print(f"{'Epoch':<8} {'Train Loss':<12} {'Val Loss':<10} {'Val Acc':<10} {'Val Rec':<10} {'Val Prec':<10} {'Val F1':<8}")
    print("-" * 75)

    train_start_time = time.time()

    for epoch in range(1, epochs + 1):
        model.train()
        running_loss = 0.0
        train_targets = []
        train_preds = []

        for features, labels in train_loader:
            optimizer.zero_grad()
            outputs = model(features)
            loss = criterion(outputs, labels)
            loss.backward()
            optimizer.step()

            running_loss += loss.item() * len(labels)
            preds = torch.argmax(outputs, dim=1).numpy()
            train_preds.extend(preds)
            train_targets.extend(labels.numpy())

        train_loss = running_loss / len(train_dataset)
        train_acc = np.mean(np.array(train_targets) == np.array(train_preds))

        val_loss, val_metrics = evaluate(model, val_loader, criterion)
        val_acc = val_metrics["accuracy"]
        val_rec = val_metrics["recall"]
        val_prec = val_metrics["precision"]
        val_f1 = val_metrics["f1"]

        scheduler.step(val_f1)

        is_best = val_f1 > best_val_f1
        if is_best:
            best_val_f1 = val_f1
            best_epoch = epoch
            torch.save({
                "epoch": epoch,
                "model_state_dict": model.state_dict(),
                "optimizer_state_dict": optimizer.state_dict(),
                "val_f1": val_f1,
                "val_accuracy": val_acc,
                "param_count": param_count,
            }, best_checkpoint_path)

        mark = " ★ (Best)" if is_best else ""
        print(f"{epoch:<8} {train_loss:<12.4f} {val_loss:<10.4f} {val_acc:<10.1%} {val_rec:<10.1%} {val_prec:<10.1%} {val_f1:<8.3f}{mark}")

        history.append({
            "epoch": epoch,
            "train_loss": round(train_loss, 4),
            "train_acc": round(float(train_acc), 4),
            "val_loss": round(val_loss, 4),
            "val_acc": round(val_acc, 4),
            "val_recall": round(val_rec, 4),
            "val_precision": round(val_prec, 4),
            "val_f1": round(val_f1, 4),
        })

    train_elapsed = time.time() - train_start_time
    print("-" * 75)
    print(f"[+] Hoàn tất huấn luyện trong {train_elapsed:.2f}s!")
    print(f"[+] Checkpoint tốt nhất tại Epoch {best_epoch} với Val F1 = {best_val_f1:.3f}")
    print(f"[+] File mô hình đã lưu: {best_checkpoint_path}")

    # Lưu lịch sử huấn luyện dạng JSON
    history_path = os.path.join(output_dir, "training_history.json")
    with open(history_path, "w", encoding="utf-8") as jf:
        json.dump(history, jf, indent=2)

    # Tạo báo cáo Markdown chi tiết
    best_stats = next(h for h in history if h["epoch"] == best_epoch)
    report_md = f"""# Báo Cáo Huấn Luyện Mô Hình Baseline KWS (Milestone 7)

- **Kiến trúc mô hình**: Depthwise Separable CNN (`DSCNNSmall`)
- **Số lượng tham số**: {param_count:,} parameters
- **Kích thước dự kiến**: {model_size_kb:.2f} KB (FP32) ➔ **{int8_size_kb:.2f} KB (INT8)**
- **Thời gian huấn luyện**: {train_elapsed:.2f} giây trên CPU
- **Số Epoch**: {epochs} | Batch size: {batch_size} | Learning rate: {lr}
- **Checkpoint tốt nhất**: Epoch {best_epoch}

---

## 1. Kết Quả Huấn Luyện Tốt Nhất (Validation Set — Unseen Speaker)
| Chỉ số | Giá trị | Đánh giá |
| :--- | :--- | :--- |
| **Validation Loss** | {best_stats['val_loss']:.4f} | Hội tụ ổn định |
| **Validation Accuracy** | {best_stats['val_acc']*100:.1f}% | Khả năng phân loại tổng thể |
| **Validation Recall (Độ nhạy)** | **{best_stats['val_recall']*100:.1f}%** | Nhận diện đúng từ khóa ViKa |
| **Validation Precision** | **{best_stats['val_precision']*100:.1f}%** | Độ chính xác chống kích hoạt nhầm |
| **Validation F1-Score** | **{best_stats['val_f1']:.3f}** | Cân bằng điều hòa giữa Recall & Precision |

---

## 2. Nhật Ký Huấn Luyện Từng Epoch (Training History)
| Epoch | Train Loss | Train Acc | Val Loss | Val Acc | Val Recall | Val Precision | Val F1 |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
"""
    for h in history:
        b_mark = " ★" if h["epoch"] == best_epoch else ""
        report_md += f"| {h['epoch']}{b_mark} | {h['train_loss']:.4f} | {h['train_acc']*100:.1f}% | {h['val_loss']:.4f} | {h['val_acc']*100:.1f}% | {h['val_recall']*100:.1f}% | {h['val_precision']*100:.1f}% | {h['val_f1']:.3f} |\n"

    report_path = os.path.join(output_dir, "baseline_training_report.md")
    with open(report_path, "w", encoding="utf-8") as rf:
        rf.write(report_md)

    print(f"[+] Báo cáo huấn luyện chi tiết đã lưu: {report_path}\n" + "=" * 65 + "\n")

    return {
        "best_epoch": best_epoch,
        "best_val_f1": best_val_f1,
        "param_count": param_count,
        "checkpoint_path": best_checkpoint_path,
        "report_path": report_path,
    }


def main():
    parser = argparse.ArgumentParser(description="Huấn luyện mô hình DS-CNN Baseline cho ViKa KWS")
    parser.add_argument(
        "--train-manifest",
        default="vika-kws/data/splits/train_manifest.csv",
        help="Đường dẫn file manifest tập train",
    )
    parser.add_argument(
        "--val-manifest",
        default="vika-kws/data/splits/val_manifest.csv",
        help="Đường dẫn file manifest tập validation",
    )
    parser.add_argument(
        "--base-dir",
        default="vika-kws",
        help="Thư mục gốc chứa audio",
    )
    parser.add_argument(
        "--output-dir",
        default="vika-kws/artifacts",
        help="Thư mục lưu checkpoint và báo cáo",
    )
    parser.add_argument(
        "--epochs",
        type=int,
        default=25,
        help="Số lượt huấn luyện (Epochs)",
    )
    parser.add_argument(
        "--batch-size",
        type=int,
        default=16,
        help="Kích thước batch",
    )
    parser.add_argument(
        "--lr",
        type=float,
        default=0.001,
        help="Tốc độ học (Learning rate)",
    )
    parser.add_argument(
        "--seed",
        type=int,
        default=42,
        help="Random seed",
    )

    args = parser.parse_args()

    train_kws(
        train_manifest=os.path.abspath(args.train_manifest),
        val_manifest=os.path.abspath(args.val_manifest),
        base_dir=os.path.abspath(args.base_dir),
        output_dir=os.path.abspath(args.output_dir),
        epochs=args.epochs,
        batch_size=args.batch_size,
        lr=args.lr,
        seed=args.seed,
    )


if __name__ == "__main__":
    main()
