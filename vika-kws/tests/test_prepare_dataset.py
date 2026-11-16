"""
Unit tests cho quy trình chuẩn hóa âm thanh và cắt cửa sổ 1.0s (Milestone 5).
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
import soundfile as sf

from vika_kws.dataset import ManifestEntry, save_manifest
from vika_kws.audio import save_wav
from scripts.prepare_dataset import extract_windows_for_entry, process_dataset, WINDOW_SAMPLES, TARGET_PEAK


class TestPrepareDatasetModule(unittest.TestCase):
    def setUp(self):
        self.test_dir = os.path.join(os.path.dirname(__file__), "tmp_prepare")
        self.raw_dir = os.path.join(self.test_dir, "raw")
        self.proc_dir = os.path.join(self.test_dir, "processed")
        self.manifest_dir = os.path.join(self.test_dir, "manifests")
        os.makedirs(self.raw_dir, exist_ok=True)
        os.makedirs(self.proc_dir, exist_ok=True)
        os.makedirs(self.manifest_dir, exist_ok=True)

    def tearDown(self):
        if os.path.exists(self.test_dir):
            shutil.rmtree(self.test_dir, ignore_errors=True)

    def test_extract_windows_short_audio(self):
        """Kiểm tra âm thanh ngắn hơn 1.0s (< 16000 mẫu) được padding chính xác về 16000 mẫu."""
        short_audio = 0.5 * np.ones(10000, dtype=np.float32)
        entry = ManifestEntry("test_short.wav", "positive", "spk_01", phrase="ViKa", contains_vika=True)

        windows = extract_windows_for_entry(short_audio, entry, target_length=WINDOW_SAMPLES)
        self.assertEqual(len(windows), 1)
        win_audio, tag = windows[0]
        self.assertEqual(len(win_audio), 16000)

    def test_extract_windows_positive_head_and_tail(self):
        """Kiểm tra trích xuất cửa sổ chứa ViKa ở đầu và đuôi câu dài."""
        # Âm thanh dài 2.5 giây (40000 mẫu)
        long_audio = 0.4 * np.ones(40000, dtype=np.float32)

        # 1. Từ khóa ở đầu câu
        entry_head = ManifestEntry("test_head.wav", "positive", "spk_01", phrase="ViKa bật đèn", contains_vika=True)
        win_head = extract_windows_for_entry(long_audio, entry_head, target_length=WINDOW_SAMPLES)
        self.assertGreaterEqual(len(win_head), 1)
        for w, tag in win_head:
            self.assertEqual(len(w), 16000)
            self.assertIn("head", tag)

        # 2. Từ khóa ở đuôi câu
        entry_tail = ManifestEntry("test_tail.wav", "positive", "spk_01", phrase="Bật đèn lên ViKa", contains_vika=True)
        win_tail = extract_windows_for_entry(long_audio, entry_tail, target_length=WINDOW_SAMPLES)
        self.assertGreaterEqual(len(win_tail), 1)
        for w, tag in win_tail:
            self.assertEqual(len(w), 16000)
            self.assertIn("tail", tag)

    def test_extract_windows_negative_slicing(self):
        """Kiểm tra âm thanh negative được cắt thành các cửa sổ 1.0s liên tiếp."""
        # Âm thanh negative dài 3.0 giây (48000 mẫu)
        neg_audio = 0.3 * np.ones(48000, dtype=np.float32)
        entry_neg = ManifestEntry("test_neg.wav", "negative", "spk_02", phrase="Bật đèn phòng khách", contains_vika=False)

        win_neg = extract_windows_for_entry(neg_audio, entry_neg, target_length=WINDOW_SAMPLES)
        # 48000 mẫu / 16000 = đúng 3 cửa sổ
        self.assertEqual(len(win_neg), 3)
        for w, tag in win_neg:
            self.assertEqual(len(w), 16000)

    def test_process_dataset_end_to_end(self):
        """Kiểm thử toàn bộ pipeline process_dataset từ file WAV thô ra thư mục processed."""
        raw_wav1 = os.path.join(self.raw_dir, "raw1.wav")
        raw_wav2 = os.path.join(self.raw_dir, "raw2.wav")

        save_wav(raw_wav1, 0.4 * np.ones(12000, dtype=np.float32), sample_rate=16000)
        save_wav(raw_wav2, 0.6 * np.ones(32000, dtype=np.float32), sample_rate=16000)

        raw_manifest = os.path.join(self.manifest_dir, "raw_manifest.csv")
        entries = [
            ManifestEntry("raw/raw1.wav", "positive", "spk_01", phrase="ViKa", contains_vika=True),
            ManifestEntry("raw/raw2.wav", "negative", "spk_02", phrase="Chào bạn", contains_vika=False),
        ]
        save_manifest(raw_manifest, entries)

        out_manifest = os.path.join(self.manifest_dir, "processed_manifest.csv")
        stats = process_dataset(
            manifest_paths=[raw_manifest],
            output_processed_dir=self.proc_dir,
            output_manifest_path=out_manifest,
            base_dir=self.test_dir,
        )

        self.assertGreater(stats["total_windows"], 0)
        self.assertEqual(stats["rejection_stats"]["not_found"], 0)
        self.assertEqual(stats["rejection_stats"]["nan_inf"], 0)
        self.assertTrue(os.path.exists(out_manifest))


if __name__ == "__main__":
    unittest.main()
