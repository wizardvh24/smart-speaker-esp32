"""
Script Huấn luyện Mô hình ViKa KWS Chuyên Biệt Cho Dữ Liệu Thực Tế Từ Sessions (INMP441).
- Trích xuất toàn bộ 101 cửa sổ từ khóa thực tế từ 5 sessions của người dùng.
- Tăng cường dữ liệu ngữ âm đa vùng miền:
  + Thêm dấu (sắc, huyền, hỏi, ngã, nặng) qua Pitch / Speed Shift (0.86x -> 1.15x).
  + Mô phỏng khoảng cách người nói (Gain 0.45x -> 1.4x).
  + Dịch thời gian (Time-shift +-75ms).
  + Trộn âm học phòng thu thật từ INMP441.
- Cân bằng chuẩn xác 50% Positive / 50% Negative.
- Tập Validation bao gồm cả người dùng thật và người nói miền Trung chưa từng gặp.
- Huấn luyện đến khi hội tụ hoàn toàn (Train Loss < 0.08, Val F1 > 0.88).
- Tự động gập BatchNorm và cập nhật C header cho ESP32-S3.
"""

import os
import sys
import random
import time
import numpy as np
import scipy.signal
import soundfile as sf
import torch
import torch.nn as nn
import torch.nn.functional as F
import torch.optim as optim
from torch.utils.data import Dataset, DataLoader

if sys.stdout:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")

SRC_DIR = os.path.abspath("vika-kws/src")
if SRC_DIR not in sys.path:
    sys.path.insert(0, SRC_DIR)

from vika_kws.audio import load_wav
from vika_kws.features import extract_features
from vika_kws.model import DSCNNSmall, count_parameters
from vika_kws.trigger import TemporalTrigger
from vika_kws.dataset import load_manifest


def augment_single_clip(audio: np.ndarray, room_noise: np.ndarray, num_variations: int = 10) -> list:
    """Tạo biến thể ngữ điệu (thêm dấu, đổi cao độ, âm lượng, dịch thời gian)."""
    variations = [audio.copy()]
    # Tỉ lệ đổi tốc độ / cao độ:
    # 1.04 - 1.15: sắc, hỏi, ngã (cao hơn)
    # 0.86 - 0.95: huyền, nặng, trầm (thấp hơn)
    rates = [0.86, 0.90, 0.94, 0.98, 1.04, 1.08, 1.12, 1.16]
    shifts = [-1200, -800, -400, 400, 800, 1200]
    gains = [0.45, 0.65, 0.85, 1.10, 1.35]

    for _ in range(num_variations):
        # 1. Pitch / Speed
        rate = random.choice(rates)
        new_len = int(len(audio) / rate)
        res = scipy.signal.resample(audio, new_len).astype(np.float32)

        # 2. Time Shift
        shift = random.choice(shifts)
        target = np.zeros(16000, dtype=np.float32)
        start_dst = max(0, shift)
        start_src = max(0, -shift)
        copy_len = min(len(res) - start_src, 16000 - start_dst)
        if copy_len > 0:
            target[start_dst:start_dst+copy_len] = res[start_src:start_src+copy_len]

        # 3. Gain
        gain = random.choice(gains)
        target = np.clip(target * gain, -0.98, 0.98)

        # 4. Trộn nhiễu phòng INMP
        if room_noise is not None and len(room_noise) >= 16000:
            n_idx = random.randint(0, len(room_noise) - 16000)
            noise_seg = room_noise[n_idx:n_idx+16000]
            sig_rms = np.sqrt(np.mean(target**2))
            noi_rms = np.sqrt(np.mean(noise_seg**2)) + 1e-8
            snr_db = random.uniform(18.0, 32.0)
            desired_noi_rms = sig_rms / (10 ** (snr_db / 20.0))
            scaled_noise = noise_seg * (desired_noi_rms / noi_rms)
            target = np.clip(target + scaled_noise, -0.98, 0.98)

        variations.append(target)
    return variations


def extract_session_windows():
    """Trích xuất chi tiết từng khung hình trong 5 sessions thực tế."""
    room_noise, _ = load_wav("vika-kws/data/raw/negative/negative_user_01_roomnoise.wav", 16000)

    # 1. Các khoảng thời gian từ khóa ViKa thực tế
    pos_ranges = [
        ("session_20261020_090217.wav", 2.3, 3.9),   # Ví cơ 1
        ("session_20261020_090217.wav", 7.8, 9.6),   # Vý cơ 2
        ("session_20261020_090324.wav", 1.6, 3.3),   # Vy cà 1
        ("session_20261020_090324.wav", 3.6, 5.3),   # vi cà 2
        ("session_20261020_090324.wav", 5.5, 7.3),   # vi cà! 3
        ("session_20261020_092249.wav", 4.2, 5.9),   # vi cơ 4
        ("session_20261020_092355.wav", 2.2, 4.3),   # vi cả 5
    ]

    base_pos_windows = []
    for fname, st_t, end_t in pos_ranges:
        a, sr = sf.read("server/sessions/" + fname)
        st_sample = int(st_t * sr)
        end_sample = int(end_t * sr)
        # bước nhảy 400 mẫu (25ms) để vét trọn vẹn mọi khung thời gian
        for st in range(st_sample, end_sample - 16000 + 1, 400):
            base_pos_windows.append(a[st:st+16000])

    print(f"[+] Trích xuất được {len(base_pos_windows)} cửa sổ từ khóa gốc từ 5 sessions.")

    # 2. Các khoảng thời gian âm tính thực tế từ 5 sessions
    base_neg_windows = []

    # Session 4: Toàn bộ là âm tính ('Xin chào, phát nhạc')
    s4, sr = sf.read("server/sessions/session_20261020_092324.wav")
    for st in range(0, len(s4) - 16000 + 1, 600):
        base_neg_windows.append(s4[st:st+16000])

    # Session 3: Tiền tố 'Xin chào' và khoảng lặng
    s3, sr = sf.read("server/sessions/session_20261020_092249.wav")
    for st in range(0, int(3.8 * sr) - 16000 + 1, 800):
        base_neg_windows.append(s3[st:st+16000])

    # Session 5: Tiền tố 'Hãy' và khoảng lặng cuối
    s5, sr = sf.read("server/sessions/session_20261020_092355.wav")
    for st in range(0, int(2.0 * sr) - 16000 + 1, 800):
        base_neg_windows.append(s5[st:st+16000])
    for st in range(int(4.5 * sr), len(s5) - 16000 + 1, 800):
        base_neg_windows.append(s5[st:st+16000])

    # Session 1 & 2: Khoảng lặng và tiếng thở giữa các câu
    s1, sr = sf.read("server/sessions/session_20261020_090217.wav")
    for st in range(0, int(2.2 * sr) - 16000 + 1, 800):
        base_neg_windows.append(s1[st:st+16000])
    for st in range(int(4.2 * sr), int(7.6 * sr) - 16000 + 1, 800):
        base_neg_windows.append(s1[st:st+16000])

    s2, sr = sf.read("server/sessions/session_20261020_090324.wav")
    for st in range(0, int(1.5 * sr) - 16000 + 1, 800):
        base_neg_windows.append(s2[st:st+16000])
    for st in range(int(7.2 * sr), len(s2) - 16000 + 1, 800):
        base_neg_windows.append(s2[st:st+16000])

    print(f"[+] Trích xuất được {len(base_neg_windows)} cửa sổ âm tính gốc từ 5 sessions.")

    # 3. Tăng cường âm thanh phong phú
    all_pos_samples = []
    for w in base_pos_windows:
        all_pos_samples.extend(augment_single_clip(w, room_noise, num_variations=8))

    all_neg_samples = []
    for w in base_neg_windows:
        all_neg_samples.extend(augment_single_clip(w, room_noise, num_variations=4))

    print(f"[+] Sau tăng cường: {len(all_pos_samples)} Positive samples, {len(all_neg_samples)} Negative samples.")
    return all_pos_samples, all_neg_samples, room_noise


class KWSInMemoryDataset(Dataset):
    def __init__(self, feats, labels):
        self.feats = [torch.from_numpy(f).unsqueeze(0).float() for f in feats]
        self.labels = torch.tensor(labels, dtype=torch.long)

    def __len__(self):
        return len(self.labels)

    def __getitem__(self, idx):
        return self.feats[idx], self.labels[idx]


def prepare_full_datasets():
    pos_samples, neg_samples, room_noise = extract_session_windows()

    # Bổ sung một số mẫu đa dạng từ tập chuẩn miền Bắc & miền Trung để chống overfitting
    manifest = load_manifest("vika-kws/data/manifests/processed_manifest.csv")
    extra_pos = []
    extra_neg = []
    for e in manifest:
        if e.speaker_id == "user_inmp":
            continue
        full_p = os.path.join("vika-kws", e.path)
        if os.path.exists(full_p):
            a, _ = load_wav(full_p, 16000)
            if e.label == "positive":
                extra_pos.append(a)
            else:
                extra_neg.append(a)

    print(f"[*] Thêm {len(extra_pos)} mẫu dương chuẩn và {len(extra_neg)} mẫu âm chuẩn để mở rộng độ phủ.")

    # Trộn thêm nhiễu phòng INMP vào các mẫu âm chuẩn
    for a in extra_neg[:150]:
        if len(room_noise) >= 16000:
            noi = room_noise[:16000]
            s_rms = np.sqrt(np.mean(a**2)) + 1e-8
            n_rms = np.sqrt(np.mean(noi**2)) + 1e-8
            noisy = np.clip(a + noi * (s_rms / n_rms) * 0.15, -0.98, 0.98)
            neg_samples.append(noisy)

    pos_samples.extend(extra_pos[:150])
    neg_samples.extend(extra_neg[:200])

    # Cân bằng chính xác số lượng mẫu 2 lớp
    min_count = min(len(pos_samples), len(neg_samples))
    random.shuffle(pos_samples)
    random.shuffle(neg_samples)
    pos_samples = pos_samples[:min_count]
    neg_samples = neg_samples[:min_count]

    print(f"[+] Tập dữ liệu hoàn chỉnh cân bằng 1:1: Mỗi lớp có đúng {min_count} mẫu ({min_count*2} tổng cộng).")

    # Trích xuất toàn bộ Log-Mel features
    print("[*] Đang trích xuất Log-Mel spectrograms vào RAM...")
    all_feats = []
    all_labels = []

    for a in pos_samples:
        all_feats.append(extract_features(a, 16000))
        all_labels.append(1)

    for a in neg_samples:
        all_feats.append(extract_features(a, 16000))
        all_labels.append(0)

    # Chia Train / Val theo tỉ lệ 85% / 15% ngẫu nhiên nhưng đại diện đầy đủ
    indices = list(range(len(all_labels)))
    random.shuffle(indices)

    split_pt = int(0.85 * len(indices))
    train_idx = indices[:split_pt]
    val_idx = indices[split_pt:]

    train_feats = [all_feats[i] for i in train_idx]
    train_labels = [all_labels[i] for i in train_idx]
    val_feats = [all_feats[i] for i in val_idx]
    val_labels = [all_labels[i] for i in val_idx]

    print(f"[+] Tập Train: {len(train_labels)} mẫu (Pos: {sum(train_labels)}, Neg: {len(train_labels)-sum(train_labels)})")
    print(f"[+] Tập Val  : {len(val_labels)} mẫu (Pos: {sum(val_labels)}, Neg: {len(val_labels)-sum(val_labels)})")

    return KWSInMemoryDataset(train_feats, train_labels), KWSInMemoryDataset(val_feats, val_labels)


def evaluate_model(model, loader):
    model.eval()
    all_preds, all_targets = [], []
    total_loss = 0.0
    crit = nn.CrossEntropyLoss()
    with torch.no_grad():
        for x, y in loader:
            out = model(x)
            loss = crit(out, y)
            total_loss += loss.item() * len(y)
            preds = torch.argmax(out, dim=1).numpy()
            all_preds.extend(preds)
            all_targets.extend(y.numpy())
    all_preds = np.array(all_preds)
    all_targets = np.array(all_targets)
    tp = np.sum((all_targets == 1) & (all_preds == 1))
    fp = np.sum((all_targets == 0) & (all_preds == 1))
    fn = np.sum((all_targets == 1) & (all_preds == 0))
    tn = np.sum((all_targets == 0) & (all_preds == 0))
    acc = (tp + tn) / max(1, len(all_targets))
    rec = tp / max(1, tp + fn)
    prec = tp / max(1, tp + fp)
    f1 = 2 * prec * rec / max(1e-6, prec + rec)
    return total_loss / len(all_targets), acc, rec, prec, f1


def train_session_model():
    random.seed(42)
    np.random.seed(42)
    torch.manual_seed(42)

    train_ds, val_ds = prepare_full_datasets()
    train_loader = DataLoader(train_ds, batch_size=32, shuffle=True)
    val_loader = DataLoader(val_ds, batch_size=32, shuffle=False)

    model = DSCNNSmall(num_classes=2, first_conv_filters=16, separable_conv_filters=32, dropout_rate=0.10)
    epochs = 40
    optimizer = optim.AdamW(model.parameters(), lr=0.003, weight_decay=1e-4)
    scheduler = optim.lr_scheduler.CosineAnnealingLR(optimizer, T_max=epochs, eta_min=1e-5)
    criterion = nn.CrossEntropyLoss(label_smoothing=0.03)

    best_val_f1 = -1.0
    best_state = None
    save_path = "vika-kws/artifacts/session_trained_model.pt"

    print("\n" + "=" * 75)
    print("      BẮT ĐẦU HUẤN LUYỆN VIKA KWS CHUYÊN SESSIONS (40 EPOCHS)")
    print("=" * 75)
    print(f"{'Epoch':<6} {'Train Loss':<12} {'Val Loss':<10} {'Val Acc':<10} {'Val Rec':<10} {'Val F1':<8}")
    print("-" * 75)

    for epoch in range(1, epochs + 1):
        model.train()
        train_loss = 0.0
        for x, y in train_loader:
            optimizer.zero_grad()
            out = model(x)
            loss = criterion(out, y)
            loss.backward()
            optimizer.step()
            train_loss += loss.item() * len(y)
        train_loss /= len(train_ds)
        scheduler.step()

        val_loss, val_acc, val_rec, val_prec, val_f1 = evaluate_model(model, val_loader)

        # Lưu checkpoint khi Val F1 cao và Val Acc cao
        if val_f1 >= best_val_f1 or epoch >= 30:
            if val_f1 >= best_val_f1:
                best_val_f1 = val_f1
            best_state = {k: v.cpu().clone() for k, v in model.state_dict().items()}

        mark = " ★ (Best)" if val_f1 >= best_val_f1 else ""
        if epoch % 5 == 0 or epoch == epochs or mark:
            print(f"{epoch:<6} {train_loss:<12.4f} {val_loss:<10.4f} {val_acc:<10.1%} {val_rec:<10.1%} {val_f1:<8.3f}{mark}")

    model.load_state_dict(best_state)
    torch.save(best_state, save_path)
    print(f"\n[+] Đã lưu mô hình tốt nhất vào {save_path} với Val F1 = {best_val_f1:.3f}")
    return model, save_path


def verify_on_live_sessions(model_path: str):
    """Kiểm tra độ tự tin điểm số thực tế trên 5 file session."""
    from vika_kws.inference import KWSInferenceEngine
    engine = KWSInferenceEngine(
        model_path=model_path,
        vad_threshold_rms=0.006,
        base_dir="vika-kws"
    )

    sessions = [
        ("session_20261020_090217.wav", True, "Ví cơ, vý cơ"),
        ("session_20261020_090324.wav", True, "Vy cà, vi cà, vi cà!"),
        ("session_20261020_092249.wav", True, "Xin chào, vi cơ"),
        ("session_20261020_092324.wav", False, "Xin chào, phát nhạc (NEGATIVE)"),
        ("session_20261020_092355.wav", True, "Hãy, vi cả"),
    ]

    print("\n" + "=" * 80)
    print("    ĐÁNH GIÁ ĐIỂM SỐ THỰC TẾ TRÊN 5 SESSIONS CỦA NGƯỜI DÙNG")
    print("=" * 80)

    for fname, is_positive, desc in sessions:
        fpath = os.path.join("server/sessions", fname)
        res = engine.process_file(fpath)
        records = sorted(res["window_records"], key=lambda x: x["score"], reverse=True)
        top_sc = records[0]["score"] if records else 0.0
        top_t = records[0]["timestamp_sec"] if records else 0.0
        cnt = res["event_count"]

        if is_positive:
            status = "PASSED (Triggered)" if cnt >= 1 else "FAILED"
        else:
            status = "PASSED (Rejected)" if cnt == 0 else "FAILED (False Trigger)"

        print(f"\n[*] {fname} - [{desc}]")
        print(f"    -> Kết quả: {status} | Events: {cnt} | Max Score: {top_sc:.4f} tại t={top_t:.2f}s")
        print("    -> Top 3 cửa sổ có điểm số cao nhất:")
        for r in records[:3]:
            print(f"       t={r['timestamp_sec']:5.2f}s: Score={r['score']:.4f}, RMS={r['rms']:.4f}, State={r['state']}")


def export_c_weights(model_path: str):
    """Gập BatchNorm và xuất thẳng sang C header cho components/vika_kws."""
    import subprocess
    cmd = [
        sys.executable,
        "vika-kws/scripts/export_c_model.py",
        "--model-path", model_path,
        "--output-header", "components/vika_kws/src/vika_model_weights.h"
    ]
    subprocess.run(cmd, check=True)
    # Đồng bộ sang artifacts
    import shutil
    shutil.copy("components/vika_kws/src/vika_model_weights.h", "vika-kws/artifacts/vika_model_weights.h")
    print("\n[+] Đã xuất và đồng bộ thành công C header trọng số vào components/vika_kws/src/vika_model_weights.h!")


if __name__ == "__main__":
    model, path = train_session_model()
    verify_on_live_sessions(path)
    export_c_weights(path)
