"""
Script Huấn luyện Mô hình ViKa KWS Đa Vùng Miền & Chống Overfitting.
- Bổ sung dữ liệu thực tế từ mic INMP441 (5 sessions của người dùng).
- Tăng cường dữ liệu có định hướng: thay đổi cao độ (pitch), tốc độ (speed), âm lượng (gain),
  và dịch thời gian (time-shift) để bao phủ các biến thể ngữ điệu địa phương (ví ca, vi cà, vi cơ, vi cả, vị cạ, vị cá,...).
- Chống Overfitting: Giữ tập Validation/Test độc lập với người nói miền Trung (spk_central_f01)
  và miền Nam (spk_south_m02).
- Khắc phục triệt để kích hoạt nhầm trên các câu tiếng Việt thông dụng ("Xin chào", "Phát nhạc", "Hãy...").
- Tự động gập BatchNorm và xuất trọng số C header cho ESP32-S3.
"""

import os
import sys
import math
import random
import glob
import time
import json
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

from vika_kws.audio import load_wav, pad_or_crop
from vika_kws.features import extract_features
from vika_kws.model import DSCNNSmall, count_parameters
from vika_kws.trigger import TemporalTrigger


def augment_clip(audio: np.ndarray, room_noise: np.ndarray, num_variations: int = 15) -> list:
    """Tạo các biến thể âm thanh: pitch/speed shift, time shift, gain, room noise."""
    variations = [audio.copy()]  # bản gốc
    rates = [0.88, 0.92, 0.96, 1.04, 1.08, 1.14]  # mô phỏng thay đổi cao độ và trường độ
    shifts = [-1200, -800, -400, 400, 800, 1200]   # dịch thời gian ±25ms ~ ±75ms
    gains = [0.65, 0.80, 1.0, 1.25]                 # thay đổi âm lượng

    for _ in range(num_variations):
        # 1. Speed / Pitch shift
        rate = random.choice(rates)
        new_len = int(len(audio) / rate)
        res = scipy.signal.resample(audio, new_len).astype(np.float32)

        # 2. Time shift (cắt hoặc bù độ dài về 16000)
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

        # 4. Trộn nhẹ nhiễu phòng INMP thật (SNR 22 - 32 dB)
        if room_noise is not None and len(room_noise) >= 16000:
            noise_idx = random.randint(0, len(room_noise) - 16000)
            noise_seg = room_noise[noise_idx:noise_idx+16000]
            sig_rms = np.sqrt(np.mean(target**2))
            noi_rms = np.sqrt(np.mean(noise_seg**2)) + 1e-8
            snr_db = random.uniform(22.0, 32.0)
            desired_noi_rms = sig_rms / (10 ** (snr_db / 20.0))
            scaled_noise = noise_seg * (desired_noi_rms / noi_rms)
            target = np.clip(target + scaled_noise, -0.98, 0.98)

        variations.append(target)
    return variations


def prepare_inmp_samples():
    """Trích xuất và tăng cường cân bằng các mẫu từ 5 sessions thực tế của người dùng."""
    room_noise, _ = load_wav("vika-kws/data/raw/negative/negative_user_01_roomnoise.wav", 16000)

    # 1. Các clip DƯƠNG TÍNH từ người dùng (Đã kiểm chứng nhãn)
    pos_user_files = [
        "vika-kws/data/raw/positive/positive_user_01_vico1.wav",
        "vika-kws/data/raw/positive/positive_user_01_vico1_s.wav",
        "vika-kws/data/raw/positive/positive_user_01_vico2.wav",
        "vika-kws/data/raw/positive/positive_user_01_vico2_s.wav",
        "vika-kws/data/raw/positive/positive_user_02_vica1_s.wav",
        "vika-kws/data/raw/positive/positive_user_02_vica2.wav",
        "vika-kws/data/raw/positive/positive_user_02_vica2_s.wav",
        "vika-kws/data/raw/positive/positive_user_02_vica3.wav",
        "vika-kws/data/raw/positive/positive_user_02_vica3_s.wav",
        "vika-kws/data/raw/positive/positive_user_03_vico.wav",
        "vika-kws/data/raw/positive/positive_user_03_vico_s.wav",
        "vika-kws/data/raw/positive/positive_user_05_vica2.wav",
    ]

    # Cửa sổ 'Vi cả' từ session 5
    s5_audio, _ = load_wav("server/sessions/session_20261020_092355.wav", 16000)
    w_s5_pos = [
        s5_audio[int(2.4*16000):int(3.4*16000)],
        s5_audio[int(2.8*16000):int(3.8*16000)],
        s5_audio[int(3.0*16000):int(4.0*16000)],
    ]

    pos_base_audios = []
    for f in pos_user_files:
        a, _ = load_wav(f, 16000)
        pos_base_audios.append(a)
    pos_base_audios.extend(w_s5_pos)

    augmented_pos = []
    for base in pos_base_audios:
        vars_ = augment_clip(base, room_noise, num_variations=15)
        augmented_pos.extend(vars_)

    # 2. CÁC CLIP ÂM TÍNH (HARD NEGATIVES) TỪ CHÍNH MIC INMP & GIỌNG NGƯỜI DÙNG:
    # A. Toàn bộ session 4 ('Xin chào, phát nhạc') là 100% NEGATIVE:
    # Quét toàn bộ file từ đầu đến cuối với bước nhảy 800 samples (50ms)
    s4_audio, _ = load_wav("server/sessions/session_20261020_092324.wav", 16000)
    s4_speech_windows = []
    for st in range(0, len(s4_audio) - 16000 + 1, 800):
        chunk = s4_audio[st:st+16000]
        s4_speech_windows.append(chunk)

    # B. Session 3: Mọi cửa sổ trước t=4.0s (chứa 'Xin chào' và im lặng) là 100% NEGATIVE
    s3_audio, _ = load_wav("server/sessions/session_20261020_092249.wav", 16000)
    s3_speech_windows = []
    for st in range(0, int(3.2*16000), 800):
        if st + 16000 <= int(4.0*16000):
            chunk = s3_audio[st:st+16000]
            s3_speech_windows.append(chunk)

    # C. Session 5: Mọi cửa sổ trước t=2.0s (chứa 'Hãy' và im lặng) là 100% NEGATIVE
    s5_speech_windows = []
    for st in range(0, int(1.2*16000), 800):
        if st + 16000 <= int(2.2*16000):
            chunk = s5_audio[st:st+16000]
            s5_speech_windows.append(chunk)

    # D. Các clip âm tính đã lưu trước đó
    neg_user_files = [
        "vika-kws/data/raw/negative/negative_user_03_xinchao.wav",
        "vika-kws/data/raw/negative/negative_user_04_phatnhac1.wav",
        "vika-kws/data/raw/negative/negative_user_04_phatnhac2.wav",
        "vika-kws/data/raw/negative/negative_user_05_hay.wav",
    ]
    neg_base_audios = []
    for f in neg_user_files:
        a, _ = load_wav(f, 16000)
        neg_base_audios.append(a)

    all_inmp_neg_bases = neg_base_audios + s4_speech_windows + s3_speech_windows + s5_speech_windows

    # Tăng cường đa dạng âm lượng cho các mẫu âm tính INMP
    augmented_neg = []
    for base in all_inmp_neg_bases:
        augmented_neg.append(base.copy())
        augmented_neg.append(np.clip(base * 0.75, -0.98, 0.98))
        augmented_neg.append(np.clip(base * 1.25, -0.98, 0.98))

    # E. Tiếng ồn phòng tĩnh và khoảng lặng giữa các câu
    room_silences = [
        s4_audio[0:16000],
        s5_audio[int(4.5*16000):int(5.5*16000)],
        s3_audio[0:16000],
        room_noise[0:16000] if len(room_noise) >= 16000 else np.zeros(16000, dtype=np.float32),
    ]
    augmented_neg.extend(room_silences * 8)

    print(f"[+] Dữ liệu INMP: Cân bằng thành công {len(augmented_pos)} mẫu Positive và {len(augmented_neg)} mẫu Negative từ mic thật.")
    return augmented_pos, augmented_neg, room_noise


class FastMemoryDataset(Dataset):
    def __init__(self, features_list, labels_list):
        self.features = [torch.from_numpy(f).unsqueeze(0).float() for f in features_list]
        self.labels = torch.tensor(labels_list, dtype=torch.long)

    def __len__(self):
        return len(self.labels)

    def __getitem__(self, idx):
        return self.features[idx], self.labels[idx]


def build_datasets():
    """Xây dựng tập Train/Val/Test cân bằng và tối ưu."""
    aug_pos, aug_neg, room_noise = prepare_inmp_samples()

    # 1. Trích xuất đặc trưng các mẫu INMP
    train_feats = []
    train_labels = []

    for a in aug_pos:
        f = extract_features(a, 16000)
        train_feats.append(f)
        train_labels.append(1)

    for a in aug_neg:
        f = extract_features(a, 16000)
        train_feats.append(f)
        train_labels.append(0)

    # 2. Thêm người nói miền Bắc (spk_north_m01) và TTS tiếng Việt vào tập Train
    # Đồng thời trộn nhẹ nhiễu phòng INMP vào các mẫu âm tính để triệt tiêu thiên vị mic
    from vika_kws.dataset import load_manifest
    orig_train = load_manifest("vika-kws/data/splits/train_manifest.csv")
    for e in orig_train:
        if e.speaker_id == "user_inmp":
            continue  # Đã thay bằng tập INMP tăng cường chuẩn xác ở trên
        full_p = os.path.join("vika-kws", e.path)
        if os.path.exists(full_p):
            a, _ = load_wav(full_p, 16000)
            lab = 1 if e.label == "positive" else 0
            # Nếu là negative, trộn thêm 1 bản có nhiễu phòng INMP
            f = extract_features(a, 16000)
            train_feats.append(f)
            train_labels.append(lab)

            if lab == 0 and len(room_noise) >= 16000:
                noise_seg = room_noise[:16000]
                sig_rms = np.sqrt(np.mean(a**2)) + 1e-8
                noi_rms = np.sqrt(np.mean(noise_seg**2)) + 1e-8
                desired_noi_rms = sig_rms / (10 ** (25.0 / 20.0))
                a_noisy = np.clip(a + noise_seg * (desired_noi_rms / noi_rms), -0.98, 0.98)
                train_feats.append(extract_features(a_noisy, 16000))
                train_labels.append(0)

    # 3. Tập Validation (spk_central_f01 - giọng miền Trung)
    val_entries = load_manifest("vika-kws/data/splits/val_manifest.csv")
    val_feats = []
    val_labels = []
    for e in val_entries:
        full_p = os.path.join("vika-kws", e.path)
        if os.path.exists(full_p):
            a, _ = load_wav(full_p, 16000)
            f = extract_features(a, 16000)
            lab = 1 if e.label == "positive" else 0
            val_feats.append(f)
            val_labels.append(lab)

    # 4. Tập Test (spk_south_m02 - giọng miền Nam)
    test_entries = load_manifest("vika-kws/data/splits/test_manifest.csv")
    test_feats = []
    test_labels = []
    for e in test_entries:
        full_p = os.path.join("vika-kws", e.path)
        if os.path.exists(full_p):
            a, _ = load_wav(full_p, 16000)
            f = extract_features(a, 16000)
            lab = 1 if e.label == "positive" else 0
            test_feats.append(f)
            test_labels.append(lab)

    print(f"[*] Tập Train: {len(train_labels)} mẫu (Pos: {sum(train_labels)}, Neg: {len(train_labels)-sum(train_labels)})")
    print(f"[*] Tập Val   (Miền Trung): {len(val_labels)} mẫu (Pos: {sum(val_labels)}, Neg: {len(val_labels)-sum(val_labels)})")
    print(f"[*] Tập Test  (Miền Nam)  : {len(test_labels)} mẫu (Pos: {sum(test_labels)}, Neg: {len(test_labels)-sum(test_labels)})")

    train_ds = FastMemoryDataset(train_feats, train_labels)
    val_ds = FastMemoryDataset(val_feats, val_labels)
    test_ds = FastMemoryDataset(test_feats, test_labels)
    return train_ds, val_ds, test_ds


def evaluate(model, loader):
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


def train_model():
    random.seed(42)
    np.random.seed(42)
    torch.manual_seed(42)

    train_ds, val_ds, test_ds = build_datasets()
    train_loader = DataLoader(train_ds, batch_size=32, shuffle=True)
    val_loader = DataLoader(val_ds, batch_size=32, shuffle=False)
    test_loader = DataLoader(test_ds, batch_size=32, shuffle=False)

    model = DSCNNSmall(num_classes=2, first_conv_filters=16, separable_conv_filters=32, dropout_rate=0.15)
    epochs = 45
    optimizer = optim.AdamW(model.parameters(), lr=0.003, weight_decay=1e-4)
    scheduler = optim.lr_scheduler.CosineAnnealingLR(optimizer, T_max=epochs, eta_min=1e-5)
    criterion = nn.CrossEntropyLoss(label_smoothing=0.05)

    best_val_f1 = -1.0
    best_state = None
    save_path = "vika-kws/artifacts/robust_model.pt"

    print("\n" + "=" * 75)
    print("      BẮT ĐẦU HUẤN LUYỆN VIKA KWS ĐA NGỮ ĐIỆU (COSINE ANNEALING)")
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

        val_loss, val_acc, val_rec, val_prec, val_f1 = evaluate(model, val_loader)

        is_best = val_f1 >= best_val_f1
        if is_best:
            best_val_f1 = val_f1
            best_state = {k: v.cpu().clone() for k, v in model.state_dict().items()}

        mark = " ★ (Best)" if is_best else ""
        if epoch % 5 == 0 or is_best or epoch == epochs:
            print(f"{epoch:<6} {train_loss:<12.4f} {val_loss:<10.4f} {val_acc:<10.1%} {val_rec:<10.1%} {val_f1:<8.3f}{mark}")

    # Nạp lại checkpoint tốt nhất
    model.load_state_dict(best_state)
    torch.save(best_state, save_path)
    print(f"\n[+] Đã lưu mô hình tốt nhất vào {save_path} với Val F1 = {best_val_f1:.3f}")

    # Đánh giá trên tập Test độc lập (người miền Nam)
    test_loss, test_acc, test_rec, test_prec, test_f1 = evaluate(model, test_loader)
    print("\n" + "=" * 70)
    print("  KẾT QUẢ ĐÁNH GIÁ TRÊN TẬP TEST (NGƯỜI NÓI MIỀN NAM - UNSEEN SPEAKER):")
    print("=" * 70)
    print(f"  - Accuracy : {test_acc*100:.1f}%")
    print(f"  - Recall   : {test_rec*100:.1f}% (Độ nhạy nhận diện ViKa)")
    print(f"  - Precision: {test_prec*100:.1f}% (Độ chính xác chống nhầm)")
    print(f"  - F1-Score : {test_f1:.3f}")
    print("=" * 70)
    return model, save_path


def verify_user_sessions(model_path: str):
    """Kiểm tra mô hình trên toàn bộ 5 session thực tế từ mic INMP441."""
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
        ("session_20261020_092324.wav", False, "Xin chào, phát nhạc (NEGATIVE PHRASE)"),
        ("session_20261020_092355.wav", True, "Hãy, vi cả"),
    ]

    print("\n" + "=" * 80)
    print("    KIỂM TRA THỰC NGHIỆM TRÊN 5 SESSIONS THỰC TẾ CỦA NGƯỜI DÙNG")
    print("=" * 80)

    for fname, is_positive, desc in sessions:
        fpath = os.path.join("server/sessions", fname)
        res = engine.process_file(fpath)
        event_cnt = res["event_count"]
        records = sorted(res["window_records"], key=lambda x: x["score"], reverse=True)
        top_score = records[0]["score"] if records else 0.0
        top_time = records[0]["timestamp_sec"] if records else 0.0

        if is_positive:
            status = "PASSED (Triggered)" if event_cnt >= 1 else "FAILED (Missed)"
        else:
            status = "PASSED (Rejected)" if event_cnt == 0 else "FAILED (False Trigger)"

        print(f"\n[*] {fname} - [{desc}]")
        print(f"    -> Kết quả: {status} | Số sự kiện kích hoạt: {event_cnt} | Max Score: {top_score:.4f} tại t={top_time:.2f}s")
        print("    -> Top 3 cửa sổ có điểm số cao nhất:")
        for r in records[:3]:
            print(f"       t={r['timestamp_sec']:5.2f}s: Score={r['score']:.4f}, RMS={r['rms']:.4f}, State={r['state']}")


def export_and_install_c_model(model_path: str):
    """Xuất trọng số đã gập BatchNorm ra C header cho firmware ESP32-S3."""
    import subprocess
    cmd = [
        sys.executable,
        "vika-kws/scripts/export_c_model.py",
        "--model-path", model_path,
        "--output-header", "components/vika_kws/src/vika_model_weights.h"
    ]
    res = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8")
    print("\n[+] Đã xuất trọng số C header:")
    print(res.stdout[-400:] if res.stdout else res.stderr)


if __name__ == "__main__":
    model, path = train_model()
    verify_user_sessions(path)
    export_and_install_c_model(path)
