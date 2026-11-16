"""
Unit tests cho module audio (vika_kws.audio).
"""

import os
import sys

_SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if _SRC_DIR not in sys.path:
    sys.path.insert(0, _SRC_DIR)


import os
import unittest
import numpy as np
from vika_kws.audio import load_wav, save_wav, calculate_signal_stats, pad_or_crop


class TestAudioModule(unittest.TestCase):
    def setUp(self):
        self.test_dir = os.path.join(os.path.dirname(__file__), "tmp")
        os.makedirs(self.test_dir, exist_ok=True)
        self.test_wav_path = os.path.join(self.test_dir, "test_audio.wav")

    def tearDown(self):
        if os.path.exists(self.test_wav_path):
            os.remove(self.test_wav_path)
        if os.path.exists(self.test_dir):
            try:
                os.rmdir(self.test_dir)
            except OSError:
                pass

    def test_save_and_load_wav(self):
        """Kiểm tra quy trình lưu và đọc lại WAV 16kHz."""
        sr = 16000
        t = np.linspace(0, 1.0, sr, endpoint=False, dtype=np.float32)
        original_audio = 0.6 * np.sin(2 * np.pi * 500.0 * t)

        save_wav(self.test_wav_path, original_audio, sample_rate=sr)
        self.assertTrue(os.path.exists(self.test_wav_path))

        loaded_audio, loaded_sr = load_wav(self.test_wav_path, target_sr=sr)
        self.assertEqual(loaded_sr, 16000)
        self.assertEqual(len(loaded_audio), 16000)
        self.assertEqual(loaded_audio.dtype, np.float32)

        # Sai số lượng tử hóa 16-bit PCM phải < 0.001
        mae = np.mean(np.abs(original_audio - loaded_audio))
        self.assertLess(mae, 0.001)

    def test_pad_or_crop(self):
        """Kiểm tra hàm cắt và chèn mẫu (pad/crop) về đúng 16,000 mẫu."""
        # 1. Âm thanh ngắn hơn 16000 mẫu (8000 mẫu)
        short_audio = np.ones(8000, dtype=np.float32)
        padded = pad_or_crop(short_audio, target_length=16000)
        self.assertEqual(len(padded), 16000)
        self.assertEqual(padded[0], 0.0)  # Phải được chèn 0 ở đầu

        # 2. Âm thanh dài hơn 16000 mẫu (24000 mẫu)
        long_audio = np.ones(24000, dtype=np.float32)
        cropped = pad_or_crop(long_audio, target_length=16000)
        self.assertEqual(len(cropped), 16000)

    def test_signal_stats(self):
        """Kiểm tra tính toán RMS, Peak và Silence."""
        # Âm thanh im lặng (hoàn toàn là 0)
        silent_audio = np.zeros(16000, dtype=np.float32)
        stats_silent = calculate_signal_stats(silent_audio, sample_rate=16000)
        self.assertTrue(stats_silent["is_silent"])
        self.assertEqual(stats_silent["peak"], 0.0)
        self.assertEqual(stats_silent["rms"], 0.0)

        # Âm thanh có tín hiệu rõ
        loud_audio = 0.8 * np.ones(16000, dtype=np.float32)
        stats_loud = calculate_signal_stats(loud_audio, sample_rate=16000)
        self.assertFalse(stats_loud["is_silent"])
        self.assertAlmostEqual(stats_loud["peak"], 0.8, places=3)


if __name__ == "__main__":
    unittest.main()
