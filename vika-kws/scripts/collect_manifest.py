"""
Script quét và thu thập metadata các tệp âm thanh để tự động tạo tệp Manifest CSV (Milestone 2).
Hỗ trợ quy tắc đặt tên chuẩn: {label}_{speaker_id}_{accent}_{index}.wav
Ví dụ:
  - pos_spk001_north_0001.wav
  - pos_tts-hoaimy_north_0015.wav
  - neg_spk002_south_0020.wav
  - noise_fan_none_0001.wav
"""

import os
import sys
import argparse
from typing import List

if sys.stdout:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if sys.stderr:
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

current_dir = os.path.dirname(os.path.abspath(__file__))
project_root = os.path.dirname(current_dir)
sys.path.insert(0, os.path.join(project_root, "src"))

from vika_kws.dataset import ManifestEntry, save_manifest, load_manifest, validate_manifest


def parse_filename_metadata(filename: str, rel_path: str) -> ManifestEntry:
    """Suy luận metadata từ tên file theo quy chuẩn đặt tên."""
    base_name = os.path.splitext(filename)[0]
    parts = base_name.split("_")

    label = "negative"
    speaker_id = "unknown_speaker"
    accent = "unknown"
    source = "human"
    contains_vika = False

    if len(parts) >= 3:
        tag = parts[0].lower()
        if tag in ("pos", "positive", "vika"):
            label = "positive"
            contains_vika = True
        elif tag in ("neg", "negative"):
            label = "negative"
            contains_vika = False
        elif tag in ("sil", "silence"):
            label = "silence"
            contains_vika = False
        elif tag in ("noise", "env"):
            label = "noise"
            contains_vika = False

        speaker_id = parts[1]
        accent = parts[2].lower()

        # Phát hiện source từ speaker_id
        if speaker_id.startswith("tts") or "tts" in speaker_id:
            source = "tts"
        elif speaker_id.startswith("env") or speaker_id in ("noise", "musan", "esc50"):
            source = "musan"
            accent = "none"
        else:
            source = "human"

    elif "pos" in base_name.lower() or "vika" in base_name.lower():
        label = "positive"
        contains_vika = True

    return ManifestEntry(
        path=rel_path,
        label=label,
        speaker_id=speaker_id,
        accent=accent,
        source=source,
        phrase="",
        contains_vika=contains_vika,
        split="unassigned",
    )


def collect_manifest_from_dir(audio_dir: str, output_csv: str) -> List[ManifestEntry]:
    """Quét đệ quy thư mục và thu thập manifest."""
    entries = []
    abs_audio_dir = os.path.abspath(audio_dir)

    print(f"[*] Bắt đầu quét thư mục âm thanh: {abs_audio_dir}")
    if not os.path.exists(abs_audio_dir):
        print(f"[!] Thư mục không tồn tại: {abs_audio_dir}. Tạo thư mục mới trống.")
        os.makedirs(abs_audio_dir, exist_ok=True)
        return entries

    for root, _, files in os.walk(abs_audio_dir):
        for f in sorted(files):
            if f.lower().endswith(".wav"):
                full_path = os.path.join(root, f)
                # Tính đường dẫn tương đối từ project_root
                rel_path = os.path.relpath(full_path, project_root).replace("\\", "/")
                entry = parse_filename_metadata(f, rel_path)
                entries.append(entry)

    save_manifest(output_csv, entries)
    print(f"[+] Đã thu thập {len(entries)} bản ghi vào: {output_csv}")
    return entries


def main():
    parser = argparse.ArgumentParser(description="Thu thập Metadata và tạo tệp Manifest CSV cho ViKa KWS")
    parser.add_argument(
        "--data-dir",
        default=os.path.join(project_root, "data", "processed"),
        help="Thư mục chứa các tệp WAV cần quét",
    )
    parser.add_argument(
        "--output",
        default=os.path.join(project_root, "data", "manifests", "dataset_manifest.csv"),
        help="Đường dẫn lưu tệp manifest CSV kết quả",
    )
    args = parser.parse_args()

    entries = collect_manifest_from_dir(args.data_dir, args.output)
    if entries:
        is_valid, errors, warnings = validate_manifest(entries, base_dir=project_root)
        print(f"[*] Kết quả xác thực: Hợp lệ={is_valid}, Lỗi={len(errors)}, Cảnh báo={len(warnings)}")
        if errors:
            for err in errors[:5]:
                print(f"  [LỖI] {err}")


if __name__ == "__main__":
    main()
