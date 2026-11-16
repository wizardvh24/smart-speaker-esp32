"""
Script tiền xử lý, chuẩn hóa âm thanh và cắt cửa sổ 1.0s (Milestone 5).
Đưa toàn bộ dữ liệu thô (TTS + Human) về chuẩn thống nhất:
- Tần số lấy mẫu: 16,000 Hz, 1 kênh (Mono), PCM 16-bit.
- Kích thước cửa sổ chuẩn: 1.0 giây (đúng 16,000 mẫu âm thanh).
- Chuẩn hóa biên độ đỉnh (Peak Normalization 0.85) để cân bằng âm lượng.
- Lọc bỏ mẫu im lặng, mẫu clipping, file hỏng; trích xuất cửa sổ chứa từ khóa chính xác.
"""

import os
import sys
import math
import hashlib
import argparse
from typing import List, Dict, Any, Tuple, Optional

if sys.stdout:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if sys.stderr:
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if SRC_DIR not in sys.path:
    sys.path.insert(0, SRC_DIR)

import numpy as np
import soundfile as sf
from scipy import signal

from vika_kws.audio import load_wav, save_wav, calculate_signal_stats, pad_or_crop
from vika_kws.dataset import ManifestEntry, load_manifest, save_manifest, validate_manifest


WINDOW_SAMPLES = 16000  # 1.0 giây @ 16kHz
TARGET_PEAK = 0.85      # Mức chuẩn hóa biên độ đỉnh


def extract_windows_for_entry(
    audio: np.ndarray,
    entry: ManifestEntry,
    target_length: int = WINDOW_SAMPLES,
) -> List[Tuple[np.ndarray, str]]:
    """
    Trích xuất các cửa sổ 1.0s (16,000 mẫu) từ tín hiệu âm thanh đầu vào.
    Trả về danh sách các tuple: (mảng_audio_1.0s, hậu_tố_định_danh).
    """
    total_samples = len(audio)
    windows: List[Tuple[np.ndarray, str]] = []

    # 1. Trường hợp âm thanh ngắn hơn hoặc bằng đúng 1.0 giây (<= 16000 mẫu)
    if total_samples <= target_length:
        padded = pad_or_crop(audio, target_length=target_length)
        windows.append((padded, "win00"))
        return windows

    # 2. Trường hợp âm thanh dài hơn 1.0 giây (> 16000 mẫu)
    if entry.label == "positive":
        # Xác định vị trí từ khóa dựa trên cụm từ
        phrase_lower = entry.phrase.lower().strip()

        # Từ khóa ở đầu câu (head): "ViKa, ..."
        if phrase_lower.startswith("vika"):
            # Lấy cửa sổ từ đầu (0.0s -> 1.0s)
            w1 = audio[0:target_length]
            windows.append((w1, "win_head"))
            # Thêm cửa sổ dịch nhẹ 100ms nếu audio đủ dài
            if total_samples >= target_length + 1600:
                w2 = audio[1600 : target_length + 1600]
                windows.append((w2, "win_head_shift"))

        # Từ khóa ở cuối câu (tail): "... ViKa"
        elif phrase_lower.endswith("vika") or phrase_lower.endswith("vika.") or phrase_lower.endswith("vika!"):
            # Lấy cửa sổ ở đuôi (1.0s cuối)
            w1 = audio[-target_length:]
            windows.append((w1, "win_tail"))
            # Thêm cửa sổ dịch lùi 100ms nếu audio đủ dài
            if total_samples >= target_length + 1600:
                w2 = audio[-(target_length + 1600) : -1600]
                windows.append((w2, "win_tail_shift"))

        # Từ khóa ở giữa câu hoặc độc lập
        else:
            # Lấy cửa sổ có năng lượng RMS lớn nhất (trọng tâm câu nói)
            hop = 4000  # bước nhảy 250ms
            best_rms = -1.0
            best_win = None
            best_idx = 0

            for idx, start in enumerate(range(0, total_samples - target_length + 1, hop)):
                candidate = audio[start : start + target_length]
                rms = np.sqrt(np.mean(candidate**2))
                if rms > best_rms:
                    best_rms = rms
                    best_win = candidate
                    best_idx = idx

            if best_win is not None:
                windows.append((best_win, f"win_peak_{best_idx}"))

    else:
        # Nhóm Negative: Cắt các cửa sổ liên tiếp 1.0s không chồng lấn
        hop = target_length  # 1.0s không chồng lấn
        for idx, start in enumerate(range(0, total_samples - target_length + 1, hop)):
            candidate = audio[start : start + target_length]
            rms = np.sqrt(np.mean(candidate**2))
            # Bỏ qua các cửa sổ chỉ chứa khoảng lặng nền
            if rms >= 0.005:
                windows.append((candidate, f"win_{idx:02d}"))

    return windows


def process_dataset(
    manifest_paths: List[str],
    output_processed_dir: str,
    output_manifest_path: str,
    base_dir: str,
) -> Dict[str, Any]:
    """Quy trình chuẩn hóa toàn bộ dataset và tạo processed_manifest.csv."""
    os.makedirs(os.path.join(output_processed_dir, "positive"), exist_ok=True)
    os.makedirs(os.path.join(output_processed_dir, "negative"), exist_ok=True)

    all_raw_entries: List[ManifestEntry] = []
    for mp in manifest_paths:
        abs_mp = os.path.abspath(mp)
        if os.path.exists(abs_mp):
            all_raw_entries.extend(load_manifest(abs_mp))

    print("\n" + "=" * 65)
    print("      VIKA KWS — TIỀN XỬ LÝ ÂM THANH & CẮT CỬA SỔ 1.0 GIÂY")
    print("=" * 65)
    print(f"[*] Tổng số mẫu thô đầu vào: {len(all_raw_entries)}")
    print(f"[*] Thư mục lưu kết quả: {output_processed_dir}")
    print(f"[*] Manifest xuất bản: {output_manifest_path}")

    processed_entries: List[ManifestEntry] = []
    rejection_stats = {
        "not_found": 0,
        "nan_inf": 0,
        "silent": 0,
        "severe_clipping": 0,
    }

    all_peaks = []
    all_rms = []

    for idx, e in enumerate(all_raw_entries, 1):
        full_raw_path = os.path.join(base_dir, e.path)
        if not os.path.exists(full_raw_path):
            rejection_stats["not_found"] += 1
            continue

        try:
            audio, sr = load_wav(full_raw_path, target_sr=16000)
        except Exception:
            rejection_stats["not_found"] += 1
            continue

        # Kiểm tra NaN / Inf
        if np.isnan(audio).any() or np.isinf(audio).any():
            rejection_stats["nan_inf"] += 1
            continue

        # Kiểm tra clipping quá mức
        clip_ratio = np.sum(np.abs(audio) >= 0.999) / len(audio)
        if clip_ratio > 0.05:
            rejection_stats["severe_clipping"] += 1
            continue

        # Kiểm tra im lặng toàn phần
        overall_rms = np.sqrt(np.mean(audio**2))
        if overall_rms < 0.003:
            rejection_stats["silent"] += 1
            continue

        # Trích xuất các cửa sổ 1.0s
        extracted_windows = extract_windows_for_entry(audio, e, target_length=WINDOW_SAMPLES)

        for win_audio, tag in extracted_windows:
            # Kiểm tra đảm bảo đúng 16,000 mẫu
            if len(win_audio) != WINDOW_SAMPLES:
                win_audio = pad_or_crop(win_audio, target_length=WINDOW_SAMPLES)

            # Chuẩn hóa biên độ đỉnh (Peak Normalization)
            win_peak = np.max(np.abs(win_audio))
            if win_peak > 0.001:
                normalized_audio = (win_audio / win_peak) * TARGET_PEAK
            else:
                normalized_audio = win_audio

            # Tính toán thống kê chất lượng cửa sổ
            stats = calculate_signal_stats(normalized_audio, sample_rate=16000)
            all_peaks.append(stats["peak"])
            all_rms.append(stats["rms"])

            # Đặt tên file đầu ra chuẩn hóa
            content_hash = hashlib.md5(f"{normalized_audio.tobytes()}_{tag}_{idx}".encode("latin1", errors="ignore")).hexdigest()[:8]
            out_filename = f"{e.label}_{e.speaker_id}_{content_hash}_{tag}.wav"
            full_proc_path = os.path.join(output_processed_dir, e.label, out_filename)
            rel_proc_path = os.path.relpath(full_proc_path, base_dir).replace("\\", "/")

            save_wav(full_proc_path, normalized_audio, sample_rate=16000)

            proc_entry = ManifestEntry(
                path=rel_proc_path,
                label=e.label,
                speaker_id=e.speaker_id,
                accent=e.accent,
                source=e.source,
                phrase=e.phrase,
                contains_vika=e.contains_vika,
                split="unassigned",
            )
            processed_entries.append(proc_entry)

    # Lưu tệp manifest kết quả
    save_manifest(output_manifest_path, processed_entries)

    print(f"\n[+] ĐÃ HOÀN TẤT CHUẨN HÓA:")
    print(f"  * Tổng số cửa sổ 1.0s sinh ra: {len(processed_entries)}")
    pos_count = sum(1 for p in processed_entries if p.label == "positive")
    neg_count = sum(1 for p in processed_entries if p.label == "negative")
    print(f"  * Mẫu Positive (chứa ViKa): {pos_count} ({pos_count/len(processed_entries)*100:.1f}%)")
    print(f"  * Mẫu Negative: {neg_count} ({neg_count/len(processed_entries)*100:.1f}%)")
    print(f"  * Mẫu bị loại bỏ: {rejection_stats}")
    print(f"  * Peak trung bình: {np.mean(all_peaks):.3f} | RMS trung bình: {np.mean(all_rms):.4f}")

    # Xác thực tệp manifest vừa lưu
    is_valid, errs, warns = validate_manifest(processed_entries, base_dir=base_dir, check_audio_files=True)
    if is_valid:
        print("[+] KIỂM ĐỊNH MANIFEST PROCESSED: 100% HỢP LỆ VÀ ĐẠT CHUẨN!")
    else:
        print(f"[-] CẢNH BÁO KIỂM ĐỊNH: {len(errs)} lỗi:")
        for err in errs[:5]:
            print(f"    {err}")

    # Xuất báo cáo Markdown
    report_md = f"""# Báo Cáo Chuẩn Hóa Âm Thanh & Cắt Mẫu Cửa Sổ 1.0s (Milestone 5)

- **Chuẩn âm thanh đầu ra**: 16,000 Hz, 1 kênh (Mono), 16-bit PCM Signed
- **Kích thước cửa sổ**: Chính xác 16,000 mẫu = 1.000 giây
- **Mức Peak chuẩn hóa**: {TARGET_PEAK}
- **Tổng số cửa sổ 1.0s tạo thành**: {len(processed_entries)} mẫu

## 1. Phân bổ Nhãn dữ liệu Chuẩn hóa
| Nhãn | Số lượng mẫu (1.0s) | Tỷ lệ |
| :--- | :--- | :--- |
| **Positive (ViKa)** | {pos_count} | {pos_count/len(processed_entries)*100:.1f}% |
| **Negative** | {neg_count} | {neg_count/len(processed_entries)*100:.1f}% |

## 2. Thống kê Chất lượng Tín hiệu
| Chỉ số âm học | Giá trị trung bình | Giá trị nhỏ nhất | Giá trị lớn nhất |
| :--- | :--- | :--- | :--- |
| **Độ dài (Samples)** | 16,000 | 16,000 | 16,000 |
| **Thời lượng (Giây)**| 1.000s | 1.000s | 1.000s |
| **Peak Amplitude** | {np.mean(all_peaks):.3f} | {np.min(all_peaks):.3f} | {np.max(all_peaks):.3f} |
| **RMS Energy** | {np.mean(all_rms):.4f} | {np.min(all_rms):.4f} | {np.max(all_rms):.4f} |

## 3. Thống kê Mẫu Thô bị Loại bỏ
- File không tồn tại hoặc hỏng: {rejection_stats['not_found']}
- File chứa giá trị NaN / Inf: {rejection_stats['nan_inf']}
- File im lặng toàn phần: {rejection_stats['silent']}
- File bị clipping nghiêm trọng: {rejection_stats['severe_clipping']}
"""
    report_path = os.path.abspath(os.path.join(output_processed_dir, "..", "..", "artifacts", "dataset_preparation_report.md"))
    os.makedirs(os.path.dirname(report_path), exist_ok=True)
    with open(report_path, "w", encoding="utf-8") as rf:
        rf.write(report_md)

    print(f"[+] Báo cáo chuẩn hóa đã lưu: {report_path}\n" + "=" * 65 + "\n")

    return {
        "total_windows": len(processed_entries),
        "positive": pos_count,
        "negative": neg_count,
        "rejection_stats": rejection_stats,
        "report_path": report_path,
    }


def main():
    parser = argparse.ArgumentParser(description="Chuẩn hóa âm thanh và cắt cửa sổ 1.0s cho ViKa KWS")
    parser.add_argument(
        "--manifests",
        nargs="+",
        default=[
            "vika-kws/data/manifests/tts_manifest.csv",
            "vika-kws/data/manifests/human_manifest.csv",
        ],
        help="Danh sách các file manifest thô đầu vào",
    )
    parser.add_argument(
        "--output-dir",
        default="vika-kws/data/processed",
        help="Thư mục lưu các file audio 1.0s đã xử lý",
    )
    parser.add_argument(
        "--output-manifest",
        default="vika-kws/data/manifests/processed_manifest.csv",
        help="Đường dẫn file manifest kết quả",
    )
    parser.add_argument(
        "--base-dir",
        default="vika-kws",
        help="Thư mục gốc chứa các file âm thanh thô",
    )

    args = parser.parse_args()

    process_dataset(
        manifest_paths=args.manifests,
        output_processed_dir=os.path.abspath(args.output_dir),
        output_manifest_path=os.path.abspath(args.output_manifest),
        base_dir=os.path.abspath(args.base_dir),
    )


if __name__ == "__main__":
    main()
