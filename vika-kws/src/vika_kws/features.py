"""
Module trích xuất đặc trưng âm học (Mel Filterbank / Log-Mel Spectrogram).
Được thiết kế thuần túy bằng NumPy & SciPy, bảo đảm tính xác định (deterministic)
và tương thích số học 100% với giải thuật fixed-point/float trên ESP32-S3.
"""

from typing import Tuple
import numpy as np


def hz_to_mel(hz: float) -> float:
    """Chuyển đổi tần số Hertz sang thang đo Mel."""
    return 2595.0 * np.log10(1.0 + hz / 700.0)


def mel_to_hz(mel: float) -> float:
    """Chuyển đổi từ thang đo Mel sang tần số Hertz."""
    return 700.0 * (10.0 ** (mel / 2595.0) - 1.0)


def get_mel_filterbank(
    num_bins: int = 40,
    fft_size: int = 512,
    sample_rate: int = 16000,
    f_min: float = 100.0,
    f_max: float = 7800.0,
) -> np.ndarray:
    """
    Tạo ma trận dải lọc Mel hình tam giác (Triangular Mel Filterbanks).
    
    :return: Ma trận kích thước (num_fft_bins, num_bins), trong đó num_fft_bins = fft_size // 2 + 1.
    """
    num_fft_bins = fft_size // 2 + 1
    mel_min = hz_to_mel(f_min)
    mel_max = hz_to_mel(f_max)

    # Phân bố đều các điểm trung tâm trên thang đo Mel
    mel_points = np.linspace(mel_min, mel_max, num_bins + 2)
    hz_points = mel_to_hz(mel_points)

    # Chuyển đổi tần số Hz sang chỉ số bin của FFT
    bin_points = np.floor((fft_size + 1) * hz_points / sample_rate).astype(int)

    filterbank = np.zeros((num_fft_bins, num_bins), dtype=np.float32)

    for m in range(1, num_bins + 1):
        f_left = bin_points[m - 1]
        f_center = bin_points[m]
        f_right = bin_points[m + 1]

        for k in range(f_left, f_center):
            if f_center > f_left:
                filterbank[k, m - 1] = (k - f_left) / (f_center - f_left)
        for k in range(f_center, f_right):
            if f_right > f_center:
                filterbank[k, m - 1] = (f_right - k) / (f_right - f_center)

    return filterbank


# Khởi tạo sẵn một ma trận Mel Filterbank mặc định để tái sử dụng
_DEFAULT_MEL_FB = get_mel_filterbank(
    num_bins=40, fft_size=512, sample_rate=16000, f_min=100.0, f_max=7800.0
)


def extract_features(
    audio: np.ndarray,
    sample_rate: int = 16000,
    win_length: int = 480,   # 30ms @ 16kHz
    hop_length: int = 320,   # 20ms @ 16kHz
    fft_size: int = 512,
    num_mel_bins: int = 40,
    expected_frames: int = 49,
) -> np.ndarray:
    """
    Trích xuất ma trận Log-Mel Spectrogram 2D từ mảng âm thanh 1.0 giây (16,000 mẫu).
    
    :param audio: Mảng âm thanh float32 1D, độ dài 16,000 mẫu.
    :param sample_rate: Tần số lấy mẫu (mặc định 16000 Hz).
    :return: Ma trận đặc trưng 2D kích thước (expected_frames, num_mel_bins) = (49, 40).
    """
    # 1. Đảm bảo độ dài đúng 1 giây (16,000 mẫu)
    target_samples = sample_rate
    if len(audio) < target_samples:
        audio = np.pad(audio, (0, target_samples - len(audio)), mode="constant")
    elif len(audio) > target_samples:
        audio = audio[:target_samples]

    # 2. Tạo cửa sổ Hann 480 mẫu
    window = np.hanning(win_length).astype(np.float32)

    # 3. Phân mảnh khung thời gian (Framing)
    num_frames = (len(audio) - win_length) // hop_length + 1
    frames = np.zeros((num_frames, fft_size), dtype=np.float32)

    for i in range(num_frames):
        start = i * hop_length
        end = start + win_length
        frames[i, :win_length] = audio[start:end] * window

    # 4. Biến đổi Fourier thực tế (Real FFT) & Tính phổ công suất (Power Spectrum)
    mag_spectrum = np.abs(np.fft.rfft(frames, n=fft_size, axis=1))  # (num_frames, 257)
    power_spectrum = (mag_spectrum ** 2) / float(fft_size)

    # 5. Nhân với ma trận dải lọc Mel (Mel Filterbank)
    mel_energies = np.dot(power_spectrum, _DEFAULT_MEL_FB)  # (num_frames, 40)

    # 6. Lấy logarit tự nhiên với hệ số chống tràn 0
    log_mel = np.log(mel_energies + 1e-6)

    # 7. Chuẩn hóa mean-std (Per-feature normalization)
    mean = np.mean(log_mel)
    std = np.std(log_mel) + 1e-6
    normalized_mel = (log_mel - mean) / std

    # Đảm bảo đúng 49 khung thời gian
    if normalized_mel.shape[0] > expected_frames:
        normalized_mel = normalized_mel[:expected_frames, :]
    elif normalized_mel.shape[0] < expected_frames:
        pad_frames = expected_frames - normalized_mel.shape[0]
        normalized_mel = np.pad(
            normalized_mel, ((0, pad_frames), (0, 0)), mode="constant"
        )

    return normalized_mel.astype(np.float32)
