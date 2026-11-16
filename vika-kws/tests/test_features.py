"""
Unit tests cho module trích xuất đặc trưng âm học (vika_kws.features).
"""

import os
import sys

_SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if _SRC_DIR not in sys.path:
    sys.path.insert(0, _SRC_DIR)


import unittest
import numpy as np
from vika_kws.features import extract_features, get_mel_filterbank


class TestFeaturesModule(unittest.TestCase):
    def test_mel_filterbank_shape(self):
        """Kiểm tra ma trận dải lọc Mel."""
        fb = get_mel_filterbank(num_bins=40, fft_size=512, sample_rate=16000)
        # fft_size // 2 + 1 = 257 bins
        self.assertEqual(fb.shape, (257, 40))
        self.assertFalse(np.isnan(fb).any())
        self.assertFalse(np.isinf(fb).any())

    def test_feature_extraction_shape(self):
        """Kiểm tra ma trận đặc trưng Log-Mel có đúng kích thước (49, 40)."""
        sr = 16000
        # Tạo tín hiệu hỗn hợp 1.0 giây
        t = np.linspace(0, 1.0, sr, endpoint=False, dtype=np.float32)
        audio = 0.5 * np.sin(2 * np.pi * 300.0 * t) + 0.3 * np.sin(2 * np.pi * 1200.0 * t)

        features = extract_features(audio, sample_rate=sr)
        self.assertEqual(features.shape, (49, 40))
        self.assertEqual(features.dtype, np.float32)
        self.assertFalse(np.isnan(features).any(), "Ma trận đặc trưng chứa giá trị NaN!")
        self.assertFalse(np.isinf(features).any(), "Ma trận đặc trưng chứa giá trị vô cùng!")

    def test_feature_determinism(self):
        """Kiểm tra tính xác định: Cùng 1 audio phải sinh ra cùng 1 ma trận đặc trưng."""
        sr = 16000
        np.random.seed(42)
        random_audio = np.random.uniform(-0.5, 0.5, sr).astype(np.float32)

        feat1 = extract_features(random_audio, sample_rate=sr)
        feat2 = extract_features(random_audio, sample_rate=sr)

        self.assertTrue(np.array_equal(feat1, feat2))


if __name__ == "__main__":
    unittest.main()
