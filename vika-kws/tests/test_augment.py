"""
Unit tests cho Module Tăng Cường Dữ Liệu Âm Thanh (Milestone 8).
Kiểm tra tính chính xác của:
- Time shifting (zero-pad, roll, bảo toàn độ dài)
- Gain perturbation (tỉ lệ tỉ đối, chống clipping)
- Additive noise (tính đúng công thức SNR, bảo toàn từ khóa)
- SpecAugment (time & frequency masking, bảo toàn shape (49, 40))
- Pipeline AudioAugmenter (tính lặp lại với seed, bảo vệ dữ liệu)
"""

import os
import sys

_SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if _SRC_DIR not in sys.path:
    sys.path.insert(0, _SRC_DIR)


import unittest
import numpy as np

from vika_kws.augment import (
    time_shift,
    apply_gain,
    generate_noise,
    add_noise,
    spec_augment,
    AudioAugmenter,
)


class TestAugment(unittest.TestCase):
    def setUp(self):
        # Tạo tín hiệu mẫu 1.0s @ 16kHz hình sin 440Hz
        self.sr = 16000
        t = np.linspace(0, 1.0, self.sr, endpoint=False)
        self.sine_audio = (0.5 * np.sin(2 * np.pi * 440 * t)).astype(np.float32)

    def test_time_shift_zero_pad(self):
        """Kiểm tra dịch chuyển thời gian chế độ zero_pad."""
        audio = np.array([1.0, 2.0, 3.0, 4.0, 5.0], dtype=np.float32)

        # Dịch phải +2 (trễ)
        shifted_right = time_shift(audio, shift_samples=2, mode="zero_pad")
        self.assertEqual(len(shifted_right), 5)
        np.testing.assert_array_equal(shifted_right, np.array([0.0, 0.0, 1.0, 2.0, 3.0]))

        # Dịch trái -2 (sớm)
        shifted_left = time_shift(audio, shift_samples=-2, mode="zero_pad")
        self.assertEqual(len(shifted_left), 5)
        np.testing.assert_array_equal(shifted_left, np.array([3.0, 4.0, 5.0, 0.0, 0.0]))

        # Dịch 0
        shifted_zero = time_shift(audio, shift_samples=0)
        np.testing.assert_array_equal(shifted_zero, audio)

    def test_time_shift_roll(self):
        """Kiểm tra dịch chuyển thời gian chế độ roll (xoay vòng)."""
        audio = np.array([1.0, 2.0, 3.0, 4.0, 5.0], dtype=np.float32)
        rolled = time_shift(audio, shift_samples=1, mode="roll")
        np.testing.assert_array_equal(rolled, np.array([5.0, 1.0, 2.0, 3.0, 4.0]))

    def test_apply_gain(self):
        """Kiểm tra điều chỉnh gain và giới hạn clipping."""
        audio = np.array([-0.5, 0.0, 0.5, 0.9], dtype=np.float32)

        # Giảm âm 0.8x
        attenuated = apply_gain(audio, gain_factor=0.8)
        expected = np.array([-0.4, 0.0, 0.4, 0.72], dtype=np.float32)
        np.testing.assert_allclose(attenuated, expected, atol=1e-5)

        # Tăng âm 2.0x -> kiểm tra clipping limit 0.99
        boosted = apply_gain(audio, gain_factor=2.0, clip_limit=0.99)
        self.assertTrue(np.all(boosted <= 0.99))
        self.assertTrue(np.all(boosted >= -0.99))
        self.assertAlmostEqual(boosted[-1], 0.99, places=5)

    def test_generate_noise(self):
        """Kiểm tra sinh nhiễu Gaussian và Pink Noise chuẩn hóa RMS = 1.0."""
        rng = np.random.RandomState(42)
        samples = 16000

        noise_gauss = generate_noise(samples, noise_type="gaussian", rng=rng)
        self.assertEqual(len(noise_gauss), samples)
        rms_gauss = np.sqrt(np.mean(noise_gauss ** 2))
        self.assertAlmostEqual(rms_gauss, 1.0, places=2)

        noise_pink = generate_noise(samples, noise_type="pink", rng=rng)
        self.assertEqual(len(noise_pink), samples)
        rms_pink = np.sqrt(np.mean(noise_pink ** 2))
        self.assertAlmostEqual(rms_pink, 1.0, places=2)

    def test_add_noise_snr(self):
        """Kiểm tra thêm nhiễu tuân thủ công thức SNR toán học."""
        rng = np.random.RandomState(123)
        target_snr = 15.0

        noisy_audio = add_noise(self.sine_audio, snr_db=target_snr, noise_type="gaussian", rng=rng)

        # Tính toán ước lượng SNR thực tế:
        # noise = noisy_audio - signal
        added_noise = noisy_audio - self.sine_audio
        signal_p = np.mean(self.sine_audio ** 2)
        noise_p = np.mean(added_noise ** 2)
        actual_snr = 10.0 * np.log10(signal_p / max(1e-12, noise_p))

        # Do mẫu ngẫu nhiên hữu hạn, sai lệch cho phép <= 1.0 dB
        self.assertAlmostEqual(actual_snr, target_snr, delta=1.0)
        self.assertFalse(np.isnan(noisy_audio).any())
        self.assertFalse(np.isinf(noisy_audio).any())

    def test_add_noise_silent_safety(self):
        """Kiểm tra tín hiệu im lặng hoàn toàn không bị lỗi chia cho 0."""
        silent = np.zeros(16000, dtype=np.float32)
        res = add_noise(silent, snr_db=10.0)
        np.testing.assert_array_equal(res, silent)

    def test_spec_augment(self):
        """Kiểm tra SpecAugment che dải tần số và khung thời gian trên spectrogram."""
        rng = np.random.RandomState(42)
        spec = np.ones((49, 40), dtype=np.float32) * 2.0

        aug_spec = spec_augment(
            spec,
            max_time_mask=4,
            max_freq_mask=4,
            num_time_masks=1,
            num_freq_masks=1,
            rng=rng,
        )

        self.assertEqual(aug_spec.shape, (49, 40))
        # Vì giá trị khởi tạo là 2.0, phần bị mask sẽ có giá trị nhỏ nhất (2.0)
        # Tạo ma trận có dải giá trị từ -5 đến 5
        spec_var = np.linspace(-5.0, 5.0, 49 * 40).reshape((49, 40)).astype(np.float32)
        min_val = float(np.min(spec_var))
        aug_var = spec_augment(spec_var, max_time_mask=4, max_freq_mask=4, rng=rng)
        # Số lượng phần tử mang giá trị min_val phải tăng lên do masking
        self.assertTrue(np.sum(aug_var == min_val) > 1)

    def test_audio_augmenter_reproducibility(self):
        """Kiểm tra tính tái lập tuyệt đối của AudioAugmenter khi cố định seed."""
        aug1 = AudioAugmenter(seed=999)
        aug2 = AudioAugmenter(seed=999)

        out1 = aug1.augment_waveform(self.sine_audio)
        out2 = aug2.augment_waveform(self.sine_audio)

        np.testing.assert_array_almost_equal(out1, out2)


if __name__ == "__main__":
    unittest.main()
