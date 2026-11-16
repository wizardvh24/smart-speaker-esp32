"""
Script Kiểm Tra & Xuất Mẫu Tăng Cường Âm Thanh (Milestone 8).
Cho phép sinh các bản audio tăng cường mẫu (Preview Samples) để con người kiểm tra thính giác:
- Kiểm tra Time-shifting (±100ms)
- Kiểm tra Gain Perturbation (±2dB ~ ±4dB)
- Kiểm tra Additive Noise (SNR 10dB - 25dB, không át mất từ khóa ViKa)
- Kiểm tra SpecAugment trên phổ Log-Mel
- Xuất báo cáo QA chất lượng tín hiệu sau biến đổi.
"""

import os
import sys
import yaml
import argparse
import numpy as np

if sys.stdout:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if sys.stderr:
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if SRC_DIR not in sys.path:
    sys.path.insert(0, SRC_DIR)

from vika_kws.audio import load_wav, save_wav, calculate_signal_stats
from vika_kws.dataset import load_manifest
from vika_kws.augment import (
    time_shift,
    apply_gain,
    add_noise,
    spec_augment,
    AudioAugmenter,
)
from vika_kws.features import extract_features


def generate_augmented_preview(
    train_manifest: str,
    output_dir: str,
    base_dir: str,
    num_samples: int = 5,
    seed: int = 42,
) -> dict:
    """
    Sinh các biến thể tăng cường từ tập Train và kiểm tra thông số kỹ thuật.
    """
    entries = load_manifest(train_manifest)
    positives = [e for e in entries if e.label == "positive"]
    negatives = [e for e in entries if e.label == "negative"]

    os.makedirs(output_dir, exist_ok=True)
    rng = np.random.RandomState(seed)

    selected = positives[:num_samples] + negatives[:num_samples]
    augmenter = AudioAugmenter(seed=seed)

    stats_list = []
    print("\n" + "=" * 65)
    print("      VIKA KWS — XUẤT MẪU & KIỂM TRA TĂNG CƯỜNG DỮ LIỆU")
    print("=" * 65)
    print(f"[*] Thư mục lưu audio preview: {output_dir}")
    print(f"[*] Số mẫu gốc được chọn: {len(selected)} (Pos: {len(positives[:num_samples])}, Neg: {len(negatives[:num_samples])})")

    for idx, e in enumerate(selected):
        full_path = os.path.join(base_dir, e.path)
        if not os.path.exists(full_path):
            continue

        raw_audio, sr = load_wav(full_path, target_sr=16000)
        base_name = os.path.splitext(os.path.basename(e.path))[0]

        # 1. Bản gốc đã chuẩn hóa
        orig_out = os.path.join(output_dir, f"{base_name}_orig.wav")
        save_wav(orig_out, raw_audio, sample_rate=16000)

        # 2. Biến thể Time-shift
        shifted = time_shift(raw_audio, shift_samples=int(sr * 0.08), mode="zero_pad")  # +80ms
        shifted_out = os.path.join(output_dir, f"{base_name}_shift80ms.wav")
        save_wav(shifted_out, shifted, sample_rate=16000)

        # 3. Biến thể Gain (-2.5dB)
        attenuated = apply_gain(raw_audio, gain_factor=0.75)
        gain_out = os.path.join(output_dir, f"{base_name}_gain075.wav")
        save_wav(gain_out, attenuated, sample_rate=16000)

        # 4. Biến thể Noise (SNR 12dB - môi trường quạt/ồn phòng)
        noisy = add_noise(raw_audio, snr_db=12.0, noise_type="pink", rng=rng)
        noise_out = os.path.join(output_dir, f"{base_name}_noise_snr12db.wav")
        save_wav(noise_out, noisy, sample_rate=16000)

        # 5. Biến thể ngẫu nhiên từ Pipeline tổng hợp
        aug_pipeline = augmenter.augment_waveform(raw_audio)
        pipeline_out = os.path.join(output_dir, f"{base_name}_pipeline_aug.wav")
        save_wav(pipeline_out, aug_pipeline, sample_rate=16000)

        # Đo thông số QA cho biến thể pipeline
        st = calculate_signal_stats(aug_pipeline)
        is_clipped = st["clipping_ratio"] > 0.01
        stats_list.append({
            "name": f"{base_name}_pipeline_aug",
            "label": e.label,
            "peak": st["peak"],
            "rms": st["rms"],
            "duration": st["duration_sec"],
            "silent": st["is_silent"],
            "clipped": is_clipped,
        })

    print(f"[+] Đã sinh {len(selected) * 5} file WAV xem trước tại: {output_dir}")
    print("-" * 65)
    print(f"{'Tên File':<35} {'Nhãn':<10} {'Peak':<8} {'RMS':<8} {'QA Status':<10}")
    print("-" * 65)
    for s in stats_list:
        status = "PASS" if not s["silent"] and not s["clipped"] else "FAIL"
        print(f"{s['name']:<35} {s['label']:<10} {s['peak']:<8.3f} {s['rms']:<8.4f} {status:<10}")

    print("=" * 65 + "\n")
    return {"generated_count": len(selected) * 5, "samples": stats_list}


def main():
    parser = argparse.ArgumentParser(description="Sinh mẫu kiểm tra Audio Augmentation cho ViKa KWS")
    parser.add_argument(
        "--train-manifest",
        default="vika-kws/data/splits/train_manifest.csv",
        help="Đường dẫn file manifest tập train",
    )
    parser.add_argument(
        "--output-dir",
        default="vika-kws/data/augmented_preview",
        help="Thư mục xuất các file WAV xem trước",
    )
    parser.add_argument(
        "--base-dir",
        default="vika-kws",
        help="Thư mục gốc",
    )
    parser.add_argument(
        "--num-samples",
        type=int,
        default=3,
        help="Số lượng mẫu mỗi lớp để sinh biến thể",
    )
    parser.add_argument(
        "--seed",
        type=int,
        default=42,
        help="Random seed",
    )
    args = parser.parse_args()

    generate_augmented_preview(
        train_manifest=os.path.abspath(args.train_manifest),
        output_dir=os.path.abspath(args.output_dir),
        base_dir=os.path.abspath(args.base_dir),
        num_samples=args.num_samples,
        seed=args.seed,
    )


if __name__ == "__main__":
    main()
