"""
Module xử lý và kiểm soát chất lượng tín hiệu âm thanh cho ViKa KWS.
Tương thích chuẩn 16kHz, mono, PCM Signed 16-bit.
"""

import os
from typing import Dict, Tuple, Union
import numpy as np
import soundfile as sf


def load_wav(file_path: str, target_sr: int = 16000) -> Tuple[np.ndarray, int]:
    """
    Đọc tệp âm thanh WAV và chuyển đổi thành mảng float32 chuẩn hóa [-1.0, 1.0].
    
    :param file_path: Đường dẫn tới file WAV.
    :param target_sr: Tần số lấy mẫu kỳ vọng (mặc định 16000 Hz).
    :return: (audio_array float32 mono, sample_rate int)
    """
    if not os.path.exists(file_path):
        raise FileNotFoundError(f"Audio file not found: {file_path}")

    audio, sr = sf.read(file_path, dtype="float32")

    # Nếu là âm thanh Stereo, lấy trung bình để chuyển về Mono
    if audio.ndim > 1:
        audio = np.mean(audio, axis=1)

    # Kiểm tra sample rate
    if sr != target_sr:
        # Nếu sample rate khác kỳ vọng, dùng nội suy resample bằng scipy
        from scipy import signal
        num_samples = int(len(audio) * float(target_sr) / float(sr))
        audio = signal.resample(audio, num_samples).astype(np.float32)
        sr = target_sr

    return audio, sr


def save_wav(file_path: str, audio: np.ndarray, sample_rate: int = 16000) -> str:
    """
    Lưu mảng âm thanh float32 vào tệp WAV định dạng 16-bit PCM tiêu chuẩn.
    
    :param file_path: Đường dẫn lưu tệp.
    :param audio: Mảng âm thanh float32 [-1.0, 1.0] hoặc int16.
    :param sample_rate: Tần số lấy mẫu (mặc định 16000 Hz).
    :return: Đường dẫn file đã lưu.
    """
    os.makedirs(os.path.dirname(os.path.abspath(file_path)), exist_ok=True)

    # Đảm bảo audio ở dạng 1 chiều (mono)
    if audio.ndim > 1:
        audio = np.mean(audio, axis=1)

    # Chống clipping quá dải [-1.0, 1.0]
    if audio.dtype in [np.float32, np.float64]:
        clipped = np.clip(audio, -1.0, 1.0)
    else:
        clipped = audio.astype(np.float32) / 32768.0

    sf.write(file_path, clipped, sample_rate, subtype="PCM_16")
    return file_path


def calculate_signal_stats(audio: np.ndarray, sample_rate: int = 16000) -> Dict[str, float]:
    """
    Tính toán các chỉ số thống kê chất lượng âm thanh: Peak, RMS, độ dài, tỷ lệ clipping.
    
    :param audio: Mảng âm thanh float32 chuẩn hóa [-1.0, 1.0].
    :param sample_rate: Tần số lấy mẫu (Hz).
    :return: Dictionary chứa các thông số.
    """
    if len(audio) == 0:
        return {
            "duration_sec": 0.0,
            "peak": 0.0,
            "rms": 0.0,
            "clipping_ratio": 0.0,
            "is_silent": True,
        }

    abs_audio = np.abs(audio)
    peak = float(np.max(abs_audio))
    rms = float(np.sqrt(np.mean(audio**2)))
    duration_sec = float(len(audio)) / float(sample_rate)

    # Tỷ lệ mẫu vượt ngưỡng 0.999 (bị xén đỉnh - clipping)
    clipped_samples = np.sum(abs_audio >= 0.999)
    clipping_ratio = float(clipped_samples) / float(len(audio))

    return {
        "duration_sec": round(duration_sec, 3),
        "peak": round(peak, 4),
        "rms": round(rms, 5),
        "clipping_ratio": round(clipping_ratio, 5),
        "is_silent": bool(rms < 0.005),
    }


def pad_or_crop(audio: np.ndarray, target_length: int = 16000) -> np.ndarray:
    """
    Cắt bớt hoặc chèn thêm 0 vào hai đầu để đảm bảo độ dài chính xác (1.0s = 16000 mẫu).
    
    :param audio: Mảng âm thanh float32.
    :param target_length: Số lượng mẫu kỳ vọng (mặc định 16000).
    :return: Mảng âm thanh có độ dài đúng bằng target_length.
    """
    length = len(audio)
    if length == target_length:
        return audio
    elif length > target_length:
        # Cắt lấy đoạn trung tâm
        start = (length - target_length) // 2
        return audio[start : start + target_length]
    else:
        # Chèn thêm 0 đều vào 2 đầu (zero padding)
        pad_total = target_length - length
        pad_left = pad_total // 2
        pad_right = pad_total - pad_left
        return np.pad(audio, (pad_left, pad_right), mode="constant")
