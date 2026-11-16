"""
Module Tăng Cường Dữ Liệu Âm Thanh (Audio & Feature Augmentation) có kiểm soát (Milestone 8).
Tuân thủ nghiêm ngặt các nguyên tắc cho bài toán Edge AI KWS:
1. Chỉ áp dụng cho tập Train sau khi chia Speaker-Disjoint (tuyệt đối không leak sang Val/Test).
2. Time-shift: dịch chuyển thời gian trong phạm vi ±100ms (±1,600 samples @ 16kHz).
3. Gain perturbation: thay đổi âm lượng ±2dB ~ ±4dB (hệ số 0.75 - 1.25), chống clipping.
4. Additive Noise: thêm nhiễu trắng/hồng ở tỉ số tín hiệu trên nhiễu kiểm soát (SNR >= 10dB).
   Tuyệt đối không để nhiễu át mất từ khóa ViKa.
5. SpecAugment: che ngẫu nhiên các dải tần số (Frequency Masking) và khung thời gian (Time Masking).
"""

import math
from typing import Optional, Tuple, Union
import numpy as np


def time_shift(
    audio: np.ndarray,
    shift_samples: int,
    mode: str = "zero_pad",
) -> np.ndarray:
    """
    Dịch chuyển tín hiệu âm thanh theo trục thời gian.

    Args:
        audio: Mảng tín hiệu 1D (float32).
        shift_samples: Số lượng mẫu cần dịch (> 0: trễ, < 0: sớm).
        mode: "zero_pad" (chèn số 0) hoặc "roll" (xoay vòng tuần hoàn).

    Returns:
        Mảng âm thanh sau khi dịch, có cùng độ dài với audio ban đầu.
    """
    n = len(audio)
    if n == 0 or shift_samples == 0:
        return audio.copy()

    if mode == "roll":
        return np.roll(audio, shift_samples)

    # zero_pad mode
    shifted = np.zeros_like(audio)
    if shift_samples > 0:
        # Tín hiệu dịch sang phải (trễ), đầu mút trái chèn 0
        if shift_samples < n:
            shifted[shift_samples:] = audio[: n - shift_samples]
    else:
        # Tín hiệu dịch sang trái (sớm), đầu mút phải chèn 0
        abs_shift = abs(shift_samples)
        if abs_shift < n:
            shifted[: n - abs_shift] = audio[abs_shift:]

    return shifted


def apply_gain(
    audio: np.ndarray,
    gain_factor: float,
    clip_limit: float = 0.99,
) -> np.ndarray:
    """
    Điều chỉnh âm lượng (gain) và bảo vệ chống clipping số.

    Args:
        audio: Mảng tín hiệu 1D (float32).
        gain_factor: Hệ số khuếch đại (ví dụ 0.75 đến 1.25).
        clip_limit: Giới hạn biên độ tối đa sau khi khuếch đại.

    Returns:
        Mảng âm thanh đã điều chỉnh gain.
    """
    scaled = audio * gain_factor
    return np.clip(scaled, -clip_limit, clip_limit)


def generate_noise(
    num_samples: int,
    noise_type: str = "gaussian",
    rng: Optional[np.random.RandomState] = None,
) -> np.ndarray:
    """
    Tạo tín hiệu nhiễu tổng hợp (gaussian white noise hoặc pink noise).
    """
    if rng is None:
        rng = np.random.RandomState()

    if noise_type == "gaussian":
        noise = rng.randn(num_samples).astype(np.float32)
    elif noise_type == "pink":
        # Sinh pink noise đơn giản qua lọc IIR xấp xỉ 1/f
        white = rng.randn(num_samples).astype(np.float32)
        # Bộ lọc Paul Kellet 3-pole
        b0, b1, b2 = 0.0, 0.0, 0.0
        pink = np.zeros(num_samples, dtype=np.float32)
        for i in range(num_samples):
            w = white[i]
            b0 = 0.99886 * b0 + w * 0.0555179
            b1 = 0.99332 * b1 + w * 0.0750759
            b2 = 0.96900 * b2 + w * 0.1538520
            pink[i] = b0 + b1 + b2 + w * 0.5362
        noise = pink
    else:
        noise = rng.randn(num_samples).astype(np.float32)

    # Chuẩn hóa nhiễu về RMS = 1.0
    noise_rms = np.sqrt(np.mean(noise ** 2) + 1e-12)
    return (noise / noise_rms).astype(np.float32)


def add_noise(
    audio: np.ndarray,
    snr_db: float = 15.0,
    noise_type: str = "gaussian",
    rng: Optional[np.random.RandomState] = None,
) -> np.ndarray:
    """
    Thêm nhiễu nền vào tín hiệu theo tỉ số tín hiệu trên nhiễu (SNR) cụ thể.
    Đảm bảo công thức toán học chuẩn:
        SNR_dB = 10 * log10(P_signal / P_noise)
        P_noise = P_signal / (10 ^ (SNR_dB / 10))

    Args:
        audio: Mảng tín hiệu gốc (float32).
        snr_db: Mức SNR mong muốn (dB). Thường từ 10dB (nhiều nhiễu) đến 25dB (ít nhiễu).
        noise_type: "gaussian" hoặc "pink".
        rng: Bộ sinh số ngẫu nhiên có seed để bảo đảm tính lặp lại.

    Returns:
        Mảng âm thanh đã thêm nhiễu, chuẩn hóa an toàn chống clipping.
    """
    signal_power = np.mean(audio ** 2)
    if signal_power < 1e-9:
        # Tín hiệu gần như im lặng hoàn toàn, trả về nguyên bản
        return audio.copy()

    # Tính công suất nhiễu mục tiêu
    target_noise_power = signal_power / (10.0 ** (snr_db / 10.0))
    target_noise_rms = math.sqrt(target_noise_power)

    # Sinh mẫu nhiễu đã chuẩn hóa RMS = 1.0 rồi nhân target_noise_rms
    noise = generate_noise(len(audio), noise_type=noise_type, rng=rng)
    scaled_noise = noise * target_noise_rms

    noisy_audio = audio + scaled_noise
    # Bảo vệ chống clipping: nếu peak vượt quá 0.99, scale nhẹ
    peak = np.max(np.abs(noisy_audio))
    if peak > 0.99:
        noisy_audio = noisy_audio * (0.95 / peak)

    return noisy_audio.astype(np.float32)


def spec_augment(
    mel_spectrogram: np.ndarray,
    max_time_mask: int = 4,
    max_freq_mask: int = 4,
    num_time_masks: int = 1,
    num_freq_masks: int = 1,
    rng: Optional[np.random.RandomState] = None,
) -> np.ndarray:
    """
    Áp dụng SpecAugment (Time & Frequency Masking) trên biểu diễn Log-Mel Spectrogram.
    Hỗ trợ mô hình học các đặc trưng bền vững khi một số tần số hoặc khung thời gian bị che khuất.

    Args:
        mel_spectrogram: Ma trận (T, F), ví dụ (49, 40).
        max_time_mask: Độ rộng tối đa của mặt nạ thời gian (số khung).
        max_freq_mask: Độ rộng tối đa của mặt nạ tần số (số dải Mel).
        num_time_masks: Số lượng mặt nạ thời gian.
        num_freq_masks: Số lượng mặt nạ tần số.
        rng: Bộ sinh số ngẫu nhiên.

    Returns:
        Ma trận spectrogram sau khi che mặt nạ (giữ nguyên kích thước).
    """
    if rng is None:
        rng = np.random.RandomState()

    augmented = mel_spectrogram.copy()
    time_len, freq_len = augmented.shape
    fill_value = float(np.min(augmented))

    # Time Masking
    for _ in range(num_time_masks):
        if max_time_mask > 0 and time_len > max_time_mask:
            t = rng.randint(0, max_time_mask + 1)
            t0 = rng.randint(0, time_len - t + 1)
            augmented[t0 : t0 + t, :] = fill_value

    # Frequency Masking
    for _ in range(num_freq_masks):
        if max_freq_mask > 0 and freq_len > max_freq_mask:
            f = rng.randint(0, max_freq_mask + 1)
            f0 = rng.randint(0, freq_len - f + 1)
            augmented[:, f0 : f0 + f] = fill_value

    return augmented


class AudioAugmenter:
    """
    Pipeline tăng cường dữ liệu âm thanh tổng hợp cho KWS Training.
    Tích hợp kiểm soát xác suất từng phép biến đổi và khóa seed có thể tái lập.
    """
    def __init__(
        self,
        sample_rate: int = 16000,
        time_shift_prob: float = 0.6,
        max_shift_ms: float = 100.0,
        gain_prob: float = 0.6,
        min_gain: float = 0.75,
        max_gain: float = 1.25,
        noise_prob: float = 0.6,
        snr_db_min: float = 10.0,
        snr_db_max: float = 25.0,
        spec_augment_prob: float = 0.4,
        max_time_mask: int = 4,
        max_freq_mask: int = 4,
        seed: Optional[int] = None,
    ):
        self.sample_rate = sample_rate
        self.time_shift_prob = time_shift_prob
        self.max_shift_samples = int(sample_rate * (max_shift_ms / 1000.0))
        self.gain_prob = gain_prob
        self.min_gain = min_gain
        self.max_gain = max_gain
        self.noise_prob = noise_prob
        self.snr_db_min = snr_db_min
        self.snr_db_max = snr_db_max
        self.spec_augment_prob = spec_augment_prob
        self.max_time_mask = max_time_mask
        self.max_freq_mask = max_freq_mask
        self.rng = np.random.RandomState(seed)

    def augment_waveform(self, audio: np.ndarray) -> np.ndarray:
        """Thực hiện biến đổi tín hiệu miền thời gian (Time-shift, Gain, Noise)."""
        augmented = audio.copy()

        # 1. Time Shift
        if self.time_shift_prob > 0 and self.rng.rand() < self.time_shift_prob:
            shift = self.rng.randint(-self.max_shift_samples, self.max_shift_samples + 1)
            augmented = time_shift(augmented, shift, mode="zero_pad")

        # 2. Gain Perturbation
        if self.gain_prob > 0 and self.rng.rand() < self.gain_prob:
            gain = self.rng.uniform(self.min_gain, self.max_gain)
            augmented = apply_gain(augmented, gain)

        # 3. Additive Noise
        if self.noise_prob > 0 and self.rng.rand() < self.noise_prob:
            snr = self.rng.uniform(self.snr_db_min, self.snr_db_max)
            noise_type = "pink" if self.rng.rand() < 0.5 else "gaussian"
            augmented = add_noise(augmented, snr_db=snr, noise_type=noise_type, rng=self.rng)

        return augmented

    def augment_features(self, mel_spec: np.ndarray) -> np.ndarray:
        """Thực hiện biến đổi trên Log-Mel Spectrogram (SpecAugment)."""
        if self.spec_augment_prob > 0 and self.rng.rand() < self.spec_augment_prob:
            return spec_augment(
                mel_spec,
                max_time_mask=self.max_time_mask,
                max_freq_mask=self.max_freq_mask,
                rng=self.rng,
            )
        return mel_spec
