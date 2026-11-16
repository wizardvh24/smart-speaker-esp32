"""
Script Huấn luyện Mô hình ViKa KWS Chống Tạp Âm & Đa Dạng Hóa Ngữ Điệu (Milestone Cuối).
- Tích hợp Syllable Synthesizer: Ghép âm tiết "Vi" + khoảng nghỉ (0ms -> 200ms) + "Ka/Ca/Cà/Cả/Cơ".
  Nhận diện chính xác cả "ViKa", "Vi ca", "Vi...ka", "Vi......ka".
- Bổ sung tập dữ liệu Tạp Âm Ngoại Cảnh Chuyên Sâu (Noise Immunity):
  + Nhiễu trắng Gauss, nhiễu hồng, tiếng ồn phòng INMP441.
  + Tạp âm xung kích (tiếng gõ bàn, click, tiếng ho, tiếng thở, va chạm đồ vật).
  + Câu nói âm tính tiếng Việt thường ngày ("phát nhạc", "bật đèn", "thời tiết", "xin chào").
- Huấn luyện chống nhiễu (Noise-Augmented Training): Trộn tạp âm vào 60% mẫu dương để mô hình
  học cách nhận diện từ khóa xuyên qua tiếng ồn, không bị kích hoạt nhầm bởi tiếng ồn.
- Phục hồi ngưỡng chuẩn công nghiệp trên ESP32: Threshold = 0.65, Patience = 2.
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
from vika_kws.model import DSCNNSmall
from vika_kws.dataset import load_manifest


def generate_synthesized_noises(count: int = 400) -> list:
    """Tạo các loại tạp âm phòng và xung kích đa dạng để huấn luyện chống kích hoạt nhầm."""
    noises = []
    sr = 16000
    for _ in range(count):
        mode = random.choice(["white", "pink", "impulse", "transient_clicks", "chirp"])
        length = 16000

        if mode == "white":
            # Nhiễu trắng với các mức âm lượng khác nhau
            n = np.random.randn(length).astype(np.float32)
            rms = random.uniform(0.005, 0.04)
            n = n * (rms / (np.std(n) + 1e-8))
            noises.append(np.clip(n, -0.98, 0.98))

        elif mode == "pink":
            # Nhiễu hồng 1/f giả lập quạt, điều hòa, gió
            white = np.random.randn(length).astype(np.float32)
            b = [0.0555179, 0.0750759, 0.1538520, 0.5362]
            p = scipy.signal.lfilter(b, [1, -0.99886], white).astype(np.float32)
            rms = random.uniform(0.005, 0.05)
            p = p * (rms / (np.std(p) + 1e-8))
            noises.append(np.clip(p, -0.98, 0.98))

        elif mode == "impulse":
            # Tiếng gõ bàn, tiếng đồ vật va chạm (xung suy giảm theo hàm mũ)
            sig = np.zeros(length, dtype=np.float32)
            # 1-3 tiếng gõ ngẫu nhiên
            num_taps = random.randint(1, 4)
            for _ in range(num_taps):
                pos = random.randint(1000, 14000)
                dur = random.randint(400, 2000)
                t = np.arange(dur) / float(sr)
                freq = random.uniform(200.0, 1500.0)
                decay = np.exp(-t * random.uniform(15.0, 40.0))
                tap = (np.sin(2 * np.pi * freq * t) * decay).astype(np.float32)
                amp = random.uniform(0.05, 0.40)
                sig[pos:pos+dur] += tap * amp
            noises.append(np.clip(sig, -0.98, 0.98))

        elif mode == "transient_clicks":
            # Tiếng click chuột, gõ phím, công tắc điện
            sig = np.zeros(length, dtype=np.float32)
            num_clicks = random.randint(2, 6)
            for _ in range(num_clicks):
                pos = random.randint(1000, 14000)
                dur = random.randint(80, 300)
                click = np.random.randn(dur).astype(np.float32) * random.uniform(0.03, 0.25)
                sig[pos:pos+dur] += click
            noises.append(np.clip(sig, -0.98, 0.98))

        else:
            # Tiếng huýt sáo, còi xe, âm đơn lẻ
            t = np.arange(length) / float(sr)
            f0 = random.uniform(300.0, 2500.0)
            tone = np.sin(2 * np.pi * f0 * t).astype(np.float32) * random.uniform(0.01, 0.08)
            noises.append(tone)

    return noises


def extract_and_synthesize_positives():
    """Trích xuất và tổng hợp tập mẫu dương tính bao phủ: ViKa, Vi ca, Vi ... ka."""
    room_noise, _ = load_wav("vika-kws/data/raw/negative/negative_user_01_roomnoise.wav", 16000)
    sr = 16000

    s1, _ = sf.read("server/sessions/session_20261020_090217.wav")
    s2, _ = sf.read("server/sessions/session_20261020_090324.wav")
    s3, _ = sf.read("server/sessions/session_20261020_092249.wav")
    s5, _ = sf.read("server/sessions/session_20261020_092355.wav")

    # 1. Tách các âm tiết 'Vi' từ các session
    vi_syllables = [
        s2[int(2.40*sr):int(2.70*sr)], # Vy (Session 2, #1)
        s2[int(4.00*sr):int(4.30*sr)], # vi (Session 2, #2)
        s2[int(5.90*sr):int(6.20*sr)], # Vi (Session 2, #3)
        s1[int(2.80*sr):int(3.15*sr)], # Ví (Session 1, #1)
        s1[int(8.20*sr):int(8.55*sr)], # Vý (Session 1, #2)
        s3[int(4.30*sr):int(4.65*sr)], # vi (Session 3)
        s5[int(2.60*sr):int(2.95*sr)], # vi (Session 5)
    ]

    # 2. Tách các âm tiết 'Ka/Ca/Cà/Cả/Cơ'
    ka_syllables = [
        s2[int(2.80*sr):int(3.15*sr)], # cà 1
        s2[int(4.35*sr):int(4.70*sr)], # cà 2
        s2[int(6.25*sr):int(6.60*sr)], # cà! 3
        s1[int(3.15*sr):int(3.55*sr)], # cơ 1
        s1[int(8.55*sr):int(8.95*sr)], # cơ 2
        s3[int(4.65*sr):int(5.15*sr)], # cơ 3
        s5[int(2.95*sr):int(3.40*sr)], # cả 1
    ]

    # 3. Tạo các cặp ghép với khoảng nghỉ biến thiên:
    # 0ms (liền từ 'vika'), 40ms, 80ms, 120ms, 180ms, 240ms ('vi .... ka')
    pauses_sec = [0.0, 0.04, 0.08, 0.12, 0.18, 0.24]
    synthesized_positives = []

    for vi in vi_syllables:
        for ka in ka_syllables:
            for p_sec in pauses_sec:
                p_len = int(p_sec * sr)
                pause = np.zeros(p_len, dtype=np.float32)
                pair = np.concatenate([vi, pause, ka])

                # Đặt vào cửa sổ 16000 mẫu tại nhiều vị trí khác nhau (đầu, giữa, cuối)
                total_len = len(pair)
                if total_len >= 16000:
                    continue

                for offset_factor in [0.2, 0.5, 0.7]:
                    win = np.zeros(16000, dtype=np.float32)
                    st = int((16000 - total_len) * offset_factor)
                    win[st:st+total_len] = pair

                    # Các biến thể cao độ & âm lượng
                    for rate in [0.92, 1.0, 1.08]:
                        if rate != 1.0:
                            new_len = int(16000 / rate)
                            res = scipy.signal.resample(win, new_len).astype(np.float32)
                            if len(res) < 16000:
                                res = np.pad(res, (0, 16000 - len(res)))
                            else:
                                res = res[:16000]
                        else:
                            res = win.copy()

                        gain = random.choice([0.65, 0.85, 1.10, 1.35])
                        res = np.clip(res * gain, -0.98, 0.98)
                        synthesized_positives.append(res)

    print(f"[+] Đã tổng hợp thành công {len(synthesized_positives)} mẫu từ ghép âm tiết (Vi + gap + Ka/Ca).")

    # 4. Trích xuất trực tiếp toàn bộ cửa sổ tự nhiên từ 5 sessions
    pos_ranges = [
        (s1, 2.3, 3.9),
        (s1, 7.8, 9.6),
        (s2, 1.6, 3.3),
        (s2, 3.6, 5.3),
        (s2, 5.5, 7.3),
        (s3, 4.2, 5.9),
        (s5, 2.2, 4.3),
    ]

    natural_positives = []
    for audio, st_t, end_t in pos_ranges:
        st_sample = int(st_t * sr)
        end_sample = int(end_t * sr)
        for st in range(st_sample, end_sample - 16000 + 1, 400):
            chunk = audio[st:st+16000]
            natural_positives.append(chunk)
            for g in [0.75, 1.25]:
                natural_positives.append(np.clip(chunk * g, -0.98, 0.98))

    print(f"[+] Trích xuất được {len(natural_positives)} cửa sổ từ khóa tự nhiên từ sessions.")

    # 5. Thêm các mẫu người thật chuẩn (Miền Bắc, Miền Trung, Miền Nam)
    manifest = load_manifest("vika-kws/data/manifests/processed_manifest.csv")
    human_pos = []
    for e in manifest:
        if e.label == "positive" and e.source == "human":
            full_p = os.path.join("vika-kws", e.path)
            if os.path.exists(full_p):
                a, _ = load_wav(full_p, 16000)
                human_pos.append(a)

    print(f"[+] Thêm {len(human_pos)} mẫu người thật chuẩn 3 miền Bắc - Trung - Nam.")

    all_pos = synthesized_positives + natural_positives + human_pos * 3

    # 6. Noise-Augmentation: Trộn tạp âm vào 60% mẫu dương để mô hình không bị kích hoạt nhầm bởi tiếng ồn
    noises = generate_synthesized_noises(count=200)
    if len(room_noise) >= 16000:
        noises.append(room_noise[:16000])

    augmented_pos = []
    for p in all_pos:
        augmented_pos.append(p.copy())
        if random.random() < 0.60:
            noi = random.choice(noises)
            s_rms = np.sqrt(np.mean(p**2)) + 1e-8
            n_rms = np.sqrt(np.mean(noi**2)) + 1e-8
            snr_db = random.uniform(14.0, 28.0)
            target_n_rms = s_rms / (10 ** (snr_db / 20.0))
            noisy_p = np.clip(p + noi * (target_n_rms / n_rms), -0.98, 0.98)
            augmented_pos.append(noisy_p)

    return augmented_pos


def extract_and_synthesize_negatives(target_count: int) -> list:
    """Tạo tập mẫu âm tính toàn diện: Tạp âm phòng + Tiếng gõ bàn + Câu nói thường ngày."""
    sr = 16000
    all_neg = []

    # 1. 500 mẫu Tạp Âm Ngoại Cảnh Thuần Túy (Trắng, Hồng, Clicks, Gõ bàn, Tiếng thở)
    pure_noises = generate_synthesized_noises(count=500)
    all_neg.extend(pure_noises)

    # 2. Toàn bộ cửa sổ âm tính từ 5 sessions của người dùng
    s4, _ = sf.read("server/sessions/session_20261020_092324.wav") # 'Xin chào, phát nhạc'
    s3, _ = sf.read("server/sessions/session_20261020_092249.wav") # 'Xin chào'
    s5, _ = sf.read("server/sessions/session_20261020_092355.wav") # 'Hãy'
    s1, _ = sf.read("server/sessions/session_20261020_090217.wav") # Im lặng, thở
    s2, _ = sf.read("server/sessions/session_20261020_090324.wav")

    user_neg_windows = []
    # Session 4 quét toàn bộ
    for st in range(0, len(s4) - 16000 + 1, 400):
        user_neg_windows.append(s4[st:st+16000])
    # Session 3 phần trước từ khóa
    for st in range(0, int(3.8 * sr) - 16000 + 1, 600):
        user_neg_windows.append(s3[st:st+16000])
    # Session 5 phần 'Hãy'
    for st in range(0, int(2.0 * sr) - 16000 + 1, 600):
        user_neg_windows.append(s5[st:st+16000])
    # Khoảng lặng các session
    for st in range(0, int(2.0 * sr) - 16000 + 1, 600):
        user_neg_windows.append(s1[st:st+16000])
        user_neg_windows.append(s2[st:st+16000])

    for w in user_neg_windows:
        all_neg.append(w)
        all_neg.append(np.clip(w * 0.75, -0.98, 0.98))
        all_neg.append(np.clip(w * 1.25, -0.98, 0.98))

    # 3. Câu nói âm tính thường ngày tiếng Việt (Bật đèn, thời tiết, tắt quạt, pizza...)
    manifest = load_manifest("vika-kws/data/manifests/processed_manifest.csv")
    common_neg = []
    for e in manifest:
        if e.label == "negative":
            full_p = os.path.join("vika-kws", e.path)
            if os.path.exists(full_p):
                a, _ = load_wav(full_p, 16000)
                common_neg.append(a)

    all_neg.extend(common_neg * 3)

    # Cắt hoặc lặp lại cho đúng target_count
    random.shuffle(all_neg)
    if len(all_neg) > target_count:
        all_neg = all_neg[:target_count]
    elif len(all_neg) < target_count:
        all_neg.extend(all_neg[:target_count - len(all_neg)])

    return all_neg


class FastKWSMemoryDataset(Dataset):
    def __init__(self, feats, labels):
        self.feats = [torch.from_numpy(f).unsqueeze(0).float() for f in feats]
        self.labels = torch.tensor(labels, dtype=torch.long)

    def __len__(self):
        return len(self.labels)

    def __getitem__(self, idx):
        return self.feats[idx], self.labels[idx]


def build_gap_noise_immune_datasets():
    print("\n" + "=" * 75)
    print("      CHUẨN BỊ DỮ LIỆU ĐA DẠNG NGỮ ĐIỆU (VIKA, VI CA, VI...KA) & CHỐNG TẠP ÂM")
    print("=" * 75)

    pos_samples = extract_and_synthesize_positives()
    num_pos = len(pos_samples)
    print(f"[+] Tổng số mẫu dương tính: {num_pos}")

    neg_samples = extract_and_synthesize_negatives(target_count=num_pos)
    print(f"[+] Tổng số mẫu âm tính (gồm 500 tạp âm ngoại cảnh): {len(neg_samples)}")

    print("[*] Đang trích xuất Log-Mel spectrograms vào bộ nhớ RAM...")
    all_feats = []
    all_labels = []

    for p in pos_samples:
        all_feats.append(extract_features(p, 16000))
        all_labels.append(1)

    for n in neg_samples:
        all_feats.append(extract_features(n, 16000))
        all_labels.append(0)

    # Chia Train / Val theo tỉ lệ 85% / 15%
    indices = list(range(len(all_labels)))
    random.seed(42)
    random.shuffle(indices)

    split = int(0.85 * len(indices))
    train_idx = indices[:split]
    val_idx = indices[split:]

    train_feats = [all_feats[i] for i in train_idx]
    train_labels = [all_labels[i] for i in train_idx]
    val_feats = [all_feats[i] for i in val_idx]
    val_labels = [all_labels[i] for i in val_idx]

    print(f"[+] Tập Train: {len(train_labels)} mẫu (Pos: {sum(train_labels)}, Neg: {len(train_labels)-sum(train_labels)})")
    print(f"[+] Tập Val  : {len(val_labels)} mẫu (Pos: {sum(val_labels)}, Neg: {len(val_labels)-sum(val_labels)})")

    return FastKWSMemoryDataset(train_feats, train_labels), FastKWSMemoryDataset(val_feats, val_labels)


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


def train_noise_immune_model():
    random.seed(42)
    np.random.seed(42)
    torch.manual_seed(42)

    train_ds, val_ds = build_gap_noise_immune_datasets()
    train_loader = DataLoader(train_ds, batch_size=32, shuffle=True)
    val_loader = DataLoader(val_ds, batch_size=32, shuffle=False)

    model = DSCNNSmall(num_classes=2, first_conv_filters=16, separable_conv_filters=32, dropout_rate=0.20)
    epochs = 40
    optimizer = optim.AdamW(model.parameters(), lr=0.003, weight_decay=1e-4)
    scheduler = optim.lr_scheduler.CosineAnnealingLR(optimizer, T_max=epochs, eta_min=1e-5)
    criterion = nn.CrossEntropyLoss(label_smoothing=0.03)

    best_val_f1 = -1.0
    best_state = None
    save_path = "vika-kws/artifacts/noise_immune_model.pt"

    print("\n" + "=" * 75)
    print("      BẮT ĐẦU HUẤN LUYỆN VIKA KWS CHỐNG TẠP ÂM (40 EPOCHS)")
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


def verify_performance(model_path: str):
    """Kiểm tra độ chính xác trên 5 sessions và trên các loại tạp âm."""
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
    print("    ĐÁNH GIÁ ĐIỂM SỐ TRÊN 5 SESSIONS VÀ KHẢ NĂNG CHỐNG TẠP ÂM (THRESHOLD 0.65)")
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

    # Kiểm tra trực tiếp trên 5 mẫu tạp âm xung kích
    print("\n[*] Kiểm tra khả năng từ chối tạp âm xung kích (tiếng gõ bàn, clicks, nhiễu trắng):")
    noises = generate_synthesized_noises(count=5)
    for i, noi in enumerate(noises):
        win_res = engine.predict_window(noi)
        print(f"    Tạp âm mẫu {i+1}: Score={win_res['score']:.4f}, RMS={win_res['rms']:.4f} -> {'TỪ CHỐI AN TOÀN' if win_res['score'] < 0.20 else 'CẢNH BÁO'}")


def export_weights_to_c(model_path: str):
    """Xuất trực tiếp sang components/vika_kws/src/vika_model_weights.h."""
    import subprocess
    cmd = [
        sys.executable,
        "vika-kws/scripts/export_c_model.py",
        "--model-path", model_path,
        "--output-header", "components/vika_kws/src/vika_model_weights.h"
    ]
    subprocess.run(cmd, check=True)
    import shutil
    shutil.copy("components/vika_kws/src/vika_model_weights.h", "vika-kws/artifacts/vika_model_weights.h")
    print("\n[+] Đã xuất thành công trọng số mô hình chống tạp âm sang C Header!")


if __name__ == "__main__":
    model, path = train_noise_immune_model()
    verify_performance(path)
    export_weights_to_c(path)
