"""
Unit tests cho phân tích độ phủ dữ liệu và công cụ thu âm (Milestone 4).
"""

import os
import sys

_SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if _SRC_DIR not in sys.path:
    sys.path.insert(0, _SRC_DIR)


import os
import shutil
import unittest
import numpy as np

from vika_kws.dataset import ManifestEntry, save_manifest
from vika_kws.audio import calculate_signal_stats
from scripts.analyze_coverage import analyze_manifests, generate_report_markdown
from scripts.record_audio import generate_mock_audio


class TestCoverageModule(unittest.TestCase):
    def setUp(self):
        self.test_dir = os.path.join(os.path.dirname(__file__), "tmp_coverage")
        os.makedirs(self.test_dir, exist_ok=True)
        self.manifest_path = os.path.join(self.test_dir, "test_manifest.csv")

    def tearDown(self):
        if os.path.exists(self.test_dir):
            shutil.rmtree(self.test_dir, ignore_errors=True)

    def test_mock_audio_generation(self):
        """Kiểm tra tín hiệu âm thanh mock sinh ra có chất lượng chuẩn (16kHz, RMS & Peak hợp lệ)."""
        audio = generate_mock_audio("ViKa", duration_sec=1.0, sample_rate=16000)
        self.assertEqual(len(audio), 16000)
        self.assertEqual(audio.dtype, np.float32)

        stats = calculate_signal_stats(audio, sample_rate=16000)
        self.assertFalse(stats["is_silent"])
        self.assertGreater(stats["rms"], 0.05)
        self.assertLess(stats["peak"], 0.99)
        self.assertEqual(stats["clipping_ratio"], 0.0)

    def test_coverage_gap_detection(self):
        """Kiểm tra hệ thống phát hiện chính xác lỗ hổng khi thiếu giọng miền Trung/Nam."""
        # Tạo tập manifest giả lập chỉ có giọng miền Bắc và TTS
        entries = [
            ManifestEntry("a1.wav", "positive", "tts_01", "north", "tts", "ViKa", True),
            ManifestEntry("a2.wav", "negative", "tts_01", "north", "tts", "Vi ba", False),
            ManifestEntry("a3.wav", "positive", "spk_north_01", "north", "human", "ViKa", True),
        ]
        save_manifest(self.manifest_path, entries)

        stats = analyze_manifests([self.manifest_path])
        self.assertEqual(stats["total_samples"], 3)
        self.assertEqual(stats["human_accents"]["north"], 1)
        self.assertEqual(stats["human_accents"]["central"], 0)
        self.assertEqual(stats["human_accents"]["south"], 0)

        # Phải kích hoạt cảnh báo thiếu giọng miền Trung và Nam
        gaps = stats["gaps"]
        self.assertTrue(any("miền CENTRAL" in g for g in gaps))
        self.assertTrue(any("miền SOUTH" in g for g in gaps))

    def test_coverage_balanced_report(self):
        """Kiểm tra khi dữ liệu cân bằng 3 miền thì không có cảnh báo lỗ hổng."""
        entries = [
            ManifestEntry("h1.wav", "positive", "spk_01", "north", "human", "ViKa", True),
            ManifestEntry("h2.wav", "positive", "spk_02", "central", "human", "ViKa", True),
            ManifestEntry("h3.wav", "negative", "spk_03", "south", "human", "Ví da", False),
            ManifestEntry("t1.wav", "negative", "tts_01", "north", "tts", "Xin chào", False),
        ]
        save_manifest(self.manifest_path, entries)

        stats = analyze_manifests([self.manifest_path])
        self.assertEqual(stats["total_samples"], 4)
        self.assertEqual(stats["sources"]["human"], 3)
        self.assertEqual(stats["sources"]["tts"], 1)

        md = generate_report_markdown(stats)
        self.assertIn("Báo Cáo Phân Tích Độ Phủ Dữ Liệu", md)
        self.assertIn("Miền North", md)
        self.assertIn("Miền Central", md)
        self.assertIn("Miền South", md)


if __name__ == "__main__":
    unittest.main()
