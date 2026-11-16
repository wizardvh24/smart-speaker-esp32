"""
Script kiểm soát chất lượng dữ liệu và xác thực tệp Manifest (Milestone 2).
Phát hiện: Tệp không tồn tại, nhãn sai, WAV hỏng, thiếu speaker_id, xung đột logic, trùng lặp bản ghi.
"""

import os
import sys
import argparse

if sys.stdout:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if sys.stderr:
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

current_dir = os.path.dirname(os.path.abspath(__file__))
project_root = os.path.dirname(current_dir)
sys.path.insert(0, os.path.join(project_root, "src"))

from vika_kws.dataset import load_manifest, validate_manifest, ManifestEntry, save_manifest
from vika_kws.audio import save_wav
import numpy as np


def run_validation(manifest_path: str, base_dir: str = project_root) -> bool:
    print("=" * 65)
    print("    VIKA KWS — KIỂM TRA CHẤT LƯỢNG MANIFEST & FILE ÂM THANH")
    print("=" * 65)
    print(f"Manifest File: {manifest_path}")
    print(f"Base Directory: {base_dir}")

    if not os.path.exists(manifest_path):
        print(f"\n[LỖI NGHIÊM TRỌNG] Tệp manifest không tồn tại: {manifest_path}")
        return False

    entries = load_manifest(manifest_path)
    print(f"Tổng số bản ghi: {len(entries)}")

    if len(entries) == 0:
        print("[!] Cảnh báo: Tệp manifest đang trống, chưa có bản ghi nào.")
        return True

    is_valid, errors, warnings = validate_manifest(
        entries, base_dir=base_dir, check_audio_files=True
    )

    print("\n--- THỐNG KÊ CHI TIẾT ---")
    pos_count = sum(1 for e in entries if e.label == "positive")
    neg_count = sum(1 for e in entries if e.label == "negative")
    sil_count = sum(1 for e in entries if e.label == "silence")
    noise_count = sum(1 for e in entries if e.label == "noise")
    speakers = set(e.speaker_id for e in entries if e.speaker_id)

    print(f"• Positive (ViKa) : {pos_count} mẫu")
    print(f"• Negative        : {neg_count} mẫu")
    print(f"• Silence         : {sil_count} mẫu")
    print(f"• Noise           : {noise_count} mẫu")
    print(f"• Số lượng người nói (Speakers): {len(speakers)}")

    if warnings:
        print(f"\n[!] CẢNH BÁO ({len(warnings)} cảnh báo):")
        for w in warnings[:10]:
            print(f"  - {w}")
        if len(warnings) > 10:
            print(f"  ... và {len(warnings) - 10} cảnh báo khác.")

    if errors:
        print(f"\n[X] LỖI PHÁT HIỆN ({len(errors)} lỗi):")
        for err in errors[:10]:
            print(f"  - {err}")
        if len(errors) > 10:
            print(f"  ... và {len(errors) - 10} lỗi khác.")
        print("\n=> KẾT QUẢ: MANIFEST KHÔNG HỢP LỆ (FAILED)!")
        return False

    print("\n=> KẾT QUẢ: MANIFEST HOÀN TOÀN HỢP LỆ VÀ ĐẠT CHUẨN (PASSED)!")
    return True


def run_self_test() -> bool:
    """
    Tự kiểm thử (Self-test) năng lực phát hiện lỗi của script validate_audio:
    Tạo các bản ghi giả lập chứa đầy đủ các lỗi điển hình:
    1. File không tồn tại
    2. Nhãn sai quy chuẩn
    3. Speaker ID bị thiếu
    4. Xung đột logic (nhãn positive nhưng contains_vika=False)
    5. Bản ghi trùng lặp
    """
    print("=" * 65)
    print("   VIKA KWS — SELF-TEST KIỂM THỬ NĂNG LỰC BẮT LỖI MANIFEST")
    print("=" * 65)

    temp_test_dir = os.path.join(project_root, "data", "manifests", "_self_test_tmp")
    os.makedirs(temp_test_dir, exist_ok=True)
    temp_csv = os.path.join(temp_test_dir, "test_invalid_manifest.csv")

    try:
        # Tạo 1 file WAV hợp lệ
        valid_wav = os.path.join(temp_test_dir, "sample_valid.wav")
        sr = 16000
        t = np.linspace(0, 1.0, sr, endpoint=False, dtype=np.float32)
        save_wav(valid_wav, 0.5 * np.sin(2 * np.pi * 400 * t), sample_rate=sr)

        # Tạo danh sách các bản ghi cố tình gài lỗi
        faulty_entries = [
            # Lỗi 1: File không tồn tại
            ManifestEntry("data/manifests/_self_test_tmp/non_existent.wav", "positive", "spk001", "north", "human", "", True, "train"),
            # Lỗi 2: Nhãn sai quy chuẩn ('invalid_label')
            ManifestEntry("data/manifests/_self_test_tmp/sample_valid.wav", "invalid_label", "spk001", "north", "human", "", False, "train"),
            # Lỗi 3: Thiếu speaker_id
            ManifestEntry("data/manifests/_self_test_tmp/sample_valid.wav", "negative", "", "north", "human", "", False, "train"),
            # Lỗi 4: Xung đột logic: positive nhưng contains_vika=False
            ManifestEntry("data/manifests/_self_test_tmp/sample_valid.wav", "positive", "spk002", "north", "human", "", False, "train"),
            # Lỗi 5: Trùng lặp đường dẫn
            ManifestEntry("data/manifests/_self_test_tmp/sample_valid.wav", "negative", "spk003", "north", "human", "", False, "train"),
        ]

        save_manifest(temp_csv, faulty_entries)
        is_valid, errors, warnings = validate_manifest(faulty_entries, base_dir=project_root)

        print(f"[*] Số lỗi phát hiện được: {len(errors)}")
        for e in errors:
            print(f"  [BẮT ĐƯỢC LỖI] {e}")

        # Kiểm tra xác nhận đã bắt đủ các loại lỗi
        has_not_exist = any("không tồn tại" in err for err in errors)
        has_invalid_label = any("không hợp lệ" in err for err in errors)
        has_missing_spk = any("Thiếu 'speaker_id'" in err for err in errors)
        has_logic_conflict = any("Xung đột logic" in err for err in errors)
        has_duplicate = any("Trùng lặp đường dẫn" in err for err in errors)

        all_caught = (
            has_not_exist
            and has_invalid_label
            and has_missing_spk
            and has_logic_conflict
            and has_duplicate
        )

        if all_caught and not is_valid:
            print("\n=> SELF-TEST THÀNH CÔNG: Script phát hiện chính xác 100% các loại lỗi!")
            return True
        else:
            print("\n=> SELF-TEST THẤT BẠI: Bỏ sót một số trường hợp lỗi!")
            return False

    finally:
        # Dọn dẹp thư mục tạm
        if os.path.exists(temp_test_dir):
            import shutil
            shutil.rmtree(temp_test_dir, ignore_errors=True)


def main():
    parser = argparse.ArgumentParser(description="Kiểm tra tính toàn vẹn của Manifest và tệp âm thanh")
    parser.add_argument(
        "--manifest",
        default=os.path.join(project_root, "data", "manifests", "dataset_manifest.csv"),
        help="Đường dẫn tới tệp manifest CSV cần kiểm tra",
    )
    parser.add_argument(
        "--base-dir",
        default=project_root,
        help="Thư mục gốc chứa các tệp âm thanh (mặc định là vika-kws/)",
    )
    parser.add_argument(
        "--self-test",
        action="store_true",
        help="Chạy chế độ tự kiểm thử với các trường hợp lỗi giả lập",
    )
    args = parser.parse_args()

    if args.self_test:
        success = run_self_test()
    else:
        success = run_validation(args.manifest, base_dir=args.base_dir)

    sys.exit(0 if success else 1)


if __name__ == "__main__":
    main()
