"""
Unit tests cho module dataset và manifest (vika_kws.dataset).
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
from vika_kws.dataset import (
    ManifestEntry,
    load_manifest,
    save_manifest,
    validate_manifest,
    MANIFEST_COLUMNS,
)


class TestDatasetModule(unittest.TestCase):
    def setUp(self):
        self.test_dir = os.path.join(os.path.dirname(__file__), "tmp_dataset")
        os.makedirs(self.test_dir, exist_ok=True)
        self.manifest_path = os.path.join(self.test_dir, "test_manifest.csv")

    def tearDown(self):
        if os.path.exists(self.test_dir):
            shutil.rmtree(self.test_dir, ignore_errors=True)

    def test_manifest_entry_creation_and_dict(self):
        """Kiểm tra khởi tạo ManifestEntry và chuyển đổi dictionary."""
        entry = ManifestEntry(
            path="data/raw/sample.wav",
            label="positive",
            speaker_id="spk_01",
            accent="north",
            source="tts",
            phrase="Vika bật đèn",
            contains_vika=True,
            split="train",
        )
        d = entry.to_dict()
        self.assertEqual(len(d), 8)
        self.assertEqual(d["path"], "data/raw/sample.wav")
        self.assertEqual(d["label"], "positive")
        self.assertEqual(d["speaker_id"], "spk_01")
        self.assertEqual(d["contains_vika"], "true")
        self.assertEqual(d["split"], "train")

        # Kiểm tra parse boolean contains_vika từ string "false"
        entry2 = ManifestEntry(
            path="data/raw/other.wav",
            label="negative",
            speaker_id="spk_02",
            contains_vika="false",
        )
        self.assertFalse(entry2.contains_vika)

    def test_save_and_load_manifest(self):
        """Kiểm tra lưu danh sách ManifestEntry ra CSV và load lại trọn vẹn."""
        entries = [
            ManifestEntry("audio1.wav", "positive", "spk_01", "north", "human", "Vika", True, "train"),
            ManifestEntry("audio2.wav", "negative", "spk_02", "south", "tts", "Xin chào", False, "validation"),
        ]
        save_manifest(self.manifest_path, entries)
        self.assertTrue(os.path.exists(self.manifest_path))

        loaded = load_manifest(self.manifest_path)
        self.assertEqual(len(loaded), 2)
        self.assertEqual(loaded[0].path, "audio1.wav")
        self.assertEqual(loaded[0].label, "positive")
        self.assertEqual(loaded[0].speaker_id, "spk_01")
        self.assertTrue(loaded[0].contains_vika)
        self.assertEqual(loaded[0].split, "train")

        self.assertEqual(loaded[1].path, "audio2.wav")
        self.assertEqual(loaded[1].label, "negative")
        self.assertFalse(loaded[1].contains_vika)
        self.assertEqual(loaded[1].split, "validation")

    def test_validate_manifest_logical_errors(self):
        """Kiểm tra validate_manifest phát hiện xung đột nhãn, thiếu speaker_id."""
        bad_entries = [
            # 1. Missing speaker_id
            ManifestEntry("bad1.wav", "positive", "", contains_vika=True),
            # 2. Invalid label
            ManifestEntry("bad2.wav", "invalid_label", "spk_01", contains_vika=False),
            # 3. Conflict: positive but contains_vika=False
            ManifestEntry("bad3.wav", "positive", "spk_01", contains_vika=False),
            # 4. Conflict: negative but contains_vika=True
            ManifestEntry("bad4.wav", "negative", "spk_01", contains_vika=True),
            # 5. Invalid split
            ManifestEntry("bad5.wav", "silence", "spk_01", contains_vika=False, split="unknown_split"),
        ]

        is_valid, errors, warnings = validate_manifest(bad_entries, check_audio_files=False)
        self.assertFalse(is_valid)
        self.assertGreaterEqual(len(errors), 5)
        self.assertTrue(any("Thiếu 'speaker_id'" in err for err in errors))
        self.assertTrue(any("không hợp lệ" in err for err in errors))
        self.assertTrue(any("Xung đột logic: nhãn 'positive'" in err for err in errors))
        self.assertTrue(any("Xung đột logic: nhãn 'negative'" in err for err in errors))
        self.assertTrue(any("Split 'unknown_split' không hợp lệ" in err for err in errors))

    def test_validate_manifest_audio_files(self):
        """Kiểm tra validate_manifest phát hiện lỗi định dạng WAV thực tế."""
        # Tạo file WAV hợp lệ (16kHz mono)
        valid_wav = os.path.join(self.test_dir, "valid.wav")
        sr = 16000
        audio_data = np.zeros(sr, dtype=np.float32)
        sf.write(valid_wav, audio_data, sr)

        # Tạo file WAV sai sample rate (8kHz)
        wrong_sr_wav = os.path.join(self.test_dir, "wrong_sr.wav")
        sf.write(wrong_sr_wav, np.zeros(8000, dtype=np.float32), 8000)

        # Tạo file WAV stereo (2 channels)
        stereo_wav = os.path.join(self.test_dir, "stereo.wav")
        stereo_data = np.zeros((16000, 2), dtype=np.float32)
        sf.write(stereo_wav, stereo_data, sr)

        entries = [
            ManifestEntry("valid.wav", "positive", "spk_01", contains_vika=True),
            ManifestEntry("wrong_sr.wav", "negative", "spk_02", contains_vika=False),
            ManifestEntry("stereo.wav", "noise", "spk_03", contains_vika=False),
            ManifestEntry("not_exist.wav", "negative", "spk_04", contains_vika=False),
        ]

        is_valid, errors, warnings = validate_manifest(
            entries, base_dir=self.test_dir, check_audio_files=True
        )
        self.assertFalse(is_valid)
        self.assertTrue(any("8000 Hz, yêu cầu 16000 Hz" in err for err in errors))
        self.assertTrue(any("Số kênh âm thanh sai (2 kênh" in err for err in errors))
        self.assertTrue(any("Tệp âm thanh không tồn tại" in err for err in errors))


if __name__ == "__main__":
    unittest.main()
