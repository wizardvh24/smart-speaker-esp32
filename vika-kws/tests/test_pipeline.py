"""
Unit tests cho Hệ Thống Pipeline Tự Động & Đóng Gói Phát Hành (Milestone 12).
Kiểm tra:
1. `validate-data`: Xác minh ràng buộc dữ liệu, speaker-disjoint và chuẩn hóa audio.
2. `tune-trigger`: Xác minh mô phỏng stream liên tục và chống rung chattering (Zero Chattering).
3. `package`: Đóng gói phát hành bản chính thức v1.0.0 (model.tflite, model_data.h, metadata, thresholds, SHA256SUMS).
4. Tính toàn vẹn mã băm SHA-256: Mọi file trong gói phát hành phải khớp chính xác checksum trong SHA256SUMS.
5. Tính hợp lệ của file lưu trữ nén (.zip).
"""

import os
import sys
import json
import zipfile
import hashlib
import unittest

VIKA_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
SRC_DIR = os.path.join(VIKA_ROOT, "src")
SCRIPTS_DIR = os.path.join(VIKA_ROOT, "scripts")

for p in [VIKA_ROOT, SRC_DIR, SCRIPTS_DIR]:
    if p not in sys.path:
        sys.path.insert(0, p)

from scripts.run_pipeline import (
    compute_sha256,
    stage_validate_data,
    stage_tune_trigger,
    stage_package,
)


class TestPipelineAndRelease(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.base_dir = VIKA_ROOT
        cls.artifacts_dir = os.path.join(cls.base_dir, "artifacts")
        cls.pkg_dir = os.path.join(cls.artifacts_dir, "vika-v1.0.0")
        cls.zip_path = os.path.join(cls.artifacts_dir, "release_v1.0.0.zip")

    def test_01_stage_validate_data(self):
        """Kiểm tra stage validate-data chạy thành công và bảo đảm speaker-disjoint."""
        res = stage_validate_data(self.base_dir)
        self.assertEqual(res["status"], "PASS")
        self.assertGreater(res["train_samples"], 0)
        self.assertGreater(res["val_samples"], 0)
        self.assertGreater(res["test_samples"], 0)
        self.assertEqual(len(res["test_speakers"]), 2)

    def test_02_stage_tune_trigger_zero_chattering(self):
        """Kiểm tra logic trigger không gây kích hoạt kép (Zero Chattering)."""
        res = stage_tune_trigger(self.base_dir)
        self.assertEqual(res["status"], "PASS")
        self.assertEqual(res["detected_events"], 3)

    def test_03_stage_package_structure(self):
        """Kiểm tra gói release được tạo đầy đủ tất cả các thành phần yêu cầu."""
        pkg_path = stage_package(self.base_dir, version="1.0.0")
        self.assertTrue(os.path.exists(pkg_path))

        expected_files = [
            "model.tflite",
            "model_data.h",
            "model_metadata.json",
            "thresholds.json",
            "labels.txt",
            "metrics.json",
            "evaluation_report.md",
            "README.md",
            "SHA256SUMS",
        ]
        for ef in expected_files:
            fp = os.path.join(pkg_path, ef)
            self.assertTrue(os.path.exists(fp), f"Thiếu file bắt buộc trong release package: {ef}")
            self.assertGreater(os.path.getsize(fp), 0, f"File rỗng: {ef}")

    def test_04_sha256sums_integrity(self):
        """Kiểm tra mã băm SHA-256 của từng file khớp chính xác với SHA256SUMS."""
        sha_file = os.path.join(self.pkg_dir, "SHA256SUMS")
        self.assertTrue(os.path.exists(sha_file), "Không tìm thấy file SHA256SUMS!")

        with open(sha_file, "r", encoding="utf-8") as f:
            lines = [l.strip() for l in f if l.strip()]

        self.assertGreaterEqual(len(lines), 8, "SHA256SUMS phải chứa ít nhất 8 tệp!")

        for line in lines:
            parts = line.split(maxsplit=1)
            self.assertEqual(len(parts), 2, f"Dòng SHA256SUMS sai định dạng: {line}")
            expected_hash, filename = parts[0], parts[1].strip()

            target_file = os.path.join(self.pkg_dir, filename)
            self.assertTrue(os.path.exists(target_file), f"File được liệt kê không tồn tại: {filename}")

            actual_hash = compute_sha256(target_file)
            self.assertEqual(
                actual_hash,
                expected_hash,
                f"Sai mã băm SHA-256 cho {filename}! Thực tế: {actual_hash}, Kỳ vọng: {expected_hash}",
            )

    def test_05_release_zip_validity(self):
        """Kiểm tra file zip release có thể giải nén và chứa đầy đủ cấu trúc."""
        self.assertTrue(os.path.exists(self.zip_path), f"Không tìm thấy file zip: {self.zip_path}")

        with zipfile.ZipFile(self.zip_path, "r") as zf:
            namelist = zf.namelist()
            self.assertIn("vika-v1.0.0/model.tflite", namelist)
            self.assertIn("vika-v1.0.0/model_data.h", namelist)
            self.assertIn("vika-v1.0.0/SHA256SUMS", namelist)
            self.assertIn("vika-v1.0.0/thresholds.json", namelist)

            # Test tính toàn vẹn của zip
            bad_file = zf.testzip()
            self.assertIsNone(bad_file, f"File zip bị hỏng tại: {bad_file}")


if __name__ == "__main__":
    unittest.main()
