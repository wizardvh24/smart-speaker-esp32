"""
Unit tests cho quy trình phân chia dữ liệu Speaker-Disjoint (Milestone 6).
"""

import os
import sys

_SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if _SRC_DIR not in sys.path:
    sys.path.insert(0, _SRC_DIR)


import os
import shutil
import unittest

from vika_kws.dataset import ManifestEntry, save_manifest, load_manifest
from scripts.split_dataset import split_speaker_disjoint, generate_split_report


class TestSplitDatasetModule(unittest.TestCase):
    def setUp(self):
        self.test_dir = os.path.join(os.path.dirname(__file__), "tmp_split")
        os.makedirs(self.test_dir, exist_ok=True)

    def tearDown(self):
        if os.path.exists(self.test_dir):
            shutil.rmtree(self.test_dir, ignore_errors=True)

    def test_speaker_disjoint_separation(self):
        """Kiểm tra tập Train, Val, Test có speaker_id hoàn toàn rời nhau (Zero Leakage)."""
        entries = [
            ManifestEntry("1.wav", "positive", "spk_north_01", accent="north", source="human"),
            ManifestEntry("2.wav", "negative", "spk_north_01", accent="north", source="human"),
            ManifestEntry("3.wav", "positive", "spk_central_02", accent="central", source="human"),
            ManifestEntry("4.wav", "negative", "spk_central_02", accent="central", source="human"),
            ManifestEntry("5.wav", "positive", "spk_south_03", accent="south", source="human"),
            ManifestEntry("6.wav", "negative", "spk_south_03", accent="south", source="human"),
            ManifestEntry("7.wav", "positive", "tts_vn_01", accent="north", source="tts"),
            ManifestEntry("8.wav", "negative", "tts_vn_01", accent="north", source="tts"),
            ManifestEntry("9.wav", "positive", "tts_en_02", accent="english", source="tts"),
            ManifestEntry("10.wav", "negative", "tts_en_03", accent="english", source="tts"),
        ]

        tr, val, ts, spk_sets = split_speaker_disjoint(entries)

        # Kiểm tra tính rời nhau tuyệt đối
        self.assertEqual(len(spk_sets["train"] & spk_sets["validation"]), 0)
        self.assertEqual(len(spk_sets["train"] & spk_sets["test"]), 0)
        self.assertEqual(len(spk_sets["validation"] & spk_sets["test"]), 0)

        # Tổng số mẫu phải bảo toàn
        self.assertEqual(len(tr) + len(val) + len(ts), len(entries))

        # Kiểm tra nhãn split trong từng entry
        for e in tr:
            self.assertEqual(e.split, "train")
        for e in val:
            self.assertEqual(e.split, "validation")
        for e in ts:
            self.assertEqual(e.split, "test")

    def test_split_report_generation(self):
        """Kiểm tra báo cáo markdown được tạo đầy đủ bảng biểu và cam kết nghiệm thu."""
        entries = [
            ManifestEntry("1.wav", "positive", "spk_01", accent="north", source="human"),
            ManifestEntry("2.wav", "negative", "spk_02", accent="central", source="human"),
            ManifestEntry("3.wav", "positive", "spk_03", accent="south", source="human"),
        ]
        tr, val, ts, spk_sets = split_speaker_disjoint(entries)
        report_md = generate_split_report(tr, val, ts, spk_sets)

        self.assertIn("Báo Cáo Phân Chia Tập Dữ Liệu Speaker-Disjoint", report_md)
        self.assertIn("Zero Speaker Leakage", report_md)
        self.assertIn("Train", report_md)
        self.assertIn("Validation", report_md)
        self.assertIn("Test", report_md)


if __name__ == "__main__":
    unittest.main()
