import os
import sys
import time
import wave
import logging
from typing import Optional, Union
import numpy as np
from faster_whisper import WhisperModel

# Đảm bảo xuất UTF-8 chuẩn trên Windows console
if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")

logger = logging.getLogger("STT_ENGINE")

def load_wav_to_numpy(audio_path: str) -> np.ndarray:
    """
    Đọc file WAV 16-bit PCM và chuyển đổi sang mảng float32 chuẩn hóa [-1.0, 1.0].
    Sử dụng thư viện chuẩn `wave` + `numpy` độc lập, không phụ thuộc vào ffmpeg hay PyAV container,
    đạt tốc độ giải mã cực nhanh và tương thích hoàn hảo với luồng PCM 16kHz của ESP32.
    """
    with wave.open(audio_path, "rb") as wf:
        channels = wf.getnchannels()
        sampwidth = wf.getsampwidth()
        framerate = wf.getframerate()
        nframes = wf.getnframes()
        data = wf.readframes(nframes)

    # Chuyển đổi theo độ sâu bit
    if sampwidth == 2: # 16-bit Signed PCM
        audio = np.frombuffer(data, dtype=np.int16).astype(np.float32) / 32768.0
    elif sampwidth == 4: # 32-bit Signed PCM
        audio = np.frombuffer(data, dtype=np.int32).astype(np.float32) / 2147483648.0
    elif sampwidth == 1: # 8-bit Unsigned PCM
        audio = (np.frombuffer(data, dtype=np.uint8).astype(np.float32) - 128.0) / 128.0
    else:
        raise ValueError(f"Unsupported sample width: {sampwidth} bytes")

    # Nếu file là Stereo (2 kênh), lấy trung bình kênh
    if channels > 1:
        audio = audio.reshape(-1, channels).mean(axis=1)

    return audio


DEFAULT_INITIAL_PROMPT = (
    "Trợ lý ảo loa thông minh tiếng Việt. "
    "Toán học và tính toán số học: cộng, trừ, nhân, chia, bằng bao nhiêu, tính giúp tôi, kết quả là, "
    "mũ, căn bậc hai, phần trăm, số âm, số thập phân, phân số. "
    "Ví dụ: 22 nhân 21 bằng bao nhiêu, 50 nhân 50, 100 chia 4, 15 cộng 27, 85 trừ 32, 9 nhân 8 bằng mấy. "
    "Điều khiển nhà thông minh và tra cứu: bật đèn, tắt đèn, mở quạt, tắt quạt, điều hòa, nhiệt độ, "
    "tăng âm lượng, giảm âm lượng, phát nhạc, dừng lại, thời tiết hôm nay, bây giờ là mấy giờ, hôm nay ngày mấy, "
    "bạn là ai, xin chào, tạm biệt."
)

class STTEngine:
    """
    STT Engine độc lập dựa trên faster-whisper (CTranslate2).
    Hỗ trợ nhận dạng giọng nói tiếng Việt chuẩn xác và độ trễ thấp trên CPU/GPU.
    """
    def __init__(
        self,
        model_size: str = "small",
        device: str = "auto",
        compute_type: str = "auto",
        language: str = "vi",
        initial_prompt: Optional[str] = None
    ):
        self.model_size = os.environ.get("STT_MODEL", model_size)
        self.language = language
        self.initial_prompt = initial_prompt or DEFAULT_INITIAL_PROMPT
        self._model: Optional[WhisperModel] = None

        # Tự động chọn thiết bị (GPU nếu có, ngược lại CPU int8)
        if device == "auto":
            try:
                import torch
                self.device = "cuda" if torch.cuda.is_available() else "cpu"
            except ImportError:
                self.device = "cpu"
        else:
            self.device = device

        if compute_type == "auto":
            self.compute_type = "float16" if self.device == "cuda" else "int8"
        else:
            self.compute_type = compute_type

        logger.info(
            f"STT Engine initialized with model='{self.model_size}', "
            f"device='{self.device}', compute_type='{self.compute_type}', language='{self.language}'"
        )

    def load_model(self):
        """Khởi tạo và tải model vào bộ nhớ (nếu chưa tải)"""
        if self._model is None:
            logger.info(f"Loading Whisper model '{self.model_size}'...")
            start_t = time.perf_counter()
            self._model = WhisperModel(
                self.model_size,
                device=self.device,
                compute_type=self.compute_type,
                cpu_threads=4,
            )
            elapsed = time.perf_counter() - start_t
            logger.info(f"Model '{self.model_size}' ready in {elapsed:.2f}s")

    def transcribe(
        self,
        audio_source: Union[str, np.ndarray],
        language: Optional[str] = None,
        initial_prompt: Optional[str] = None
    ) -> str:
        """
        Chuyển đổi file âm thanh WAV hoặc mảng numpy float32 thành văn bản tiếng Việt.
        
        :param audio_source: Đường dẫn tới file âm thanh (.wav) hoặc mảng np.ndarray float32
        :param language: Mã ngôn ngữ (mặc định là 'vi' cho tiếng Việt)
        :param initial_prompt: Câu mồi ngữ cảnh giúp nhận diện chuẩn xác tên riêng và từ ghép
        :return: Chuỗi văn bản đã nhận diện
        """
        self.load_model()

        if isinstance(audio_source, str):
            if not os.path.exists(audio_source):
                raise FileNotFoundError(f"Audio file not found: {audio_source}")
            audio_array = load_wav_to_numpy(audio_source)
            source_name = os.path.basename(audio_source)
        else:
            audio_array = audio_source
            source_name = "memory_buffer"

        target_lang = language or self.language
        prompt = initial_prompt or self.initial_prompt
        start_t = time.perf_counter()

        # Nhận diện giọng nói với Silero VAD (lọc bỏ khoảng lặng trước/sau câu nói để tránh ảo giác)
        # và cấu hình chống lặp từ (repetition_penalty + no_repeat_ngram_size)
        segments, info = self._model.transcribe(
            audio_array,
            language=target_lang,
            initial_prompt=prompt,
            beam_size=5,
            best_of=5,
            temperature=0.0,
            condition_on_previous_text=False,
            no_speech_threshold=0.6,
            compression_ratio_threshold=2.4,
            repetition_penalty=1.2,
            no_repeat_ngram_size=3,
            vad_filter=True,
            vad_parameters=dict(min_silence_duration_ms=400),
        )

        # Tổng hợp toàn bộ các phân đoạn thoại
        text_segments = []
        for segment in segments:
            text = segment.text.strip()
            # Bỏ qua các segment có no_speech_prob quá cao
            if hasattr(segment, "no_speech_prob") and segment.no_speech_prob > 0.7:
                continue
            text_segments.append(text)

        full_text = " ".join(text_segments).strip()

        # Bộ lọc ảo giác YouTube phổ biến của Whisper khi gặp đoạn im lặng/nhiễu
        HALLUCINATION_PATTERNS = [
            "subscribe", "la la school", "ghiền mì gõ", "không bỏ lỡ những video",
            "cảm ơn các bạn đã theo dõi", "hãy like và", "chúc các bạn một ngày",
            "những video hấp dẫn"
        ]
        lower_text = full_text.lower()
        if any(pattern in lower_text for pattern in HALLUCINATION_PATTERNS):
            logger.warning(f"Filtered Whisper hallucination artifact: \"{full_text}\"")
            full_text = ""

        elapsed = time.perf_counter() - start_t

        logger.info(
            f"Transcribed '{source_name}' in {elapsed:.2f}s "
            f"(Lang: {info.language}, Prob: {info.language_probability:.2f}) -> \"{full_text}\""
        )

        return full_text


# Instance singleton dùng chung
_default_engine: Optional[STTEngine] = None

def get_stt_engine(model_size: str = "small") -> STTEngine:
    global _default_engine
    if _default_engine is None:
        _default_engine = STTEngine(model_size=model_size)
    return _default_engine

def transcribe(audio_path: str, language: str = "vi") -> str:
    """
    Hàm interface chuẩn theo Milestone 9:
    transcribe(audio_path) -> str
    """
    engine = get_stt_engine()
    return engine.transcribe(audio_path, language=language)


if __name__ == "__main__":
    logging.basicConfig(
        level=logging.INFO,
        format="%(asctime)s [%(levelname)s] %(message)s",
        datefmt="%H:%M:%S"
    )

    if len(sys.argv) > 1:
        test_wav = sys.argv[1]
    else:
        # Tự động tìm file WAV gần nhất trong sessions/
        sessions_dir = os.path.join(os.path.dirname(__file__), "..", "sessions")
        wav_files = [
            os.path.join(sessions_dir, f)
            for f in os.listdir(sessions_dir)
            if f.endswith(".wav") and f.startswith("session_")
        ] if os.path.exists(sessions_dir) else []
        if not wav_files:
            print("Usage: python -m stt.stt_engine <path_to_wav>")
            sys.exit(1)
        test_wav = max(wav_files, key=os.path.getmtime)

    print(f"\n[TESTING STT] Processing audio file: {test_wav}")
    result = transcribe(test_wav)
    print("\n" + "=" * 60)
    print(f"KET QUA NHAN DANG TIENG VIET (STT RESULT):\n\"{result}\"")
    print("=" * 60 + "\n")
