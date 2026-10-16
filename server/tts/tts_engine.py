import os
import sys
import io
import time
import wave
import json
import logging
import asyncio
import urllib.parse
from typing import Optional, Tuple
import av
import httpx
import edge_tts

# Đảm bảo UTF-8 trên Windows console
if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")

logger = logging.getLogger("TTS_ENGINE")

CONFIG_PATH = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "config.json")
SESSIONS_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "sessions")
os.makedirs(SESSIONS_DIR, exist_ok=True)

DEFAULT_VOICE = "vi-VN-HoaiMyNeural" # Giọng nữ miền Bắc tự nhiên, truyền cảm

def load_config() -> dict:
    if os.path.exists(CONFIG_PATH):
        try:
            with open(CONFIG_PATH, "r", encoding="utf-8") as f:
                return json.load(f)
        except Exception as e:
            logger.warning(f"Failed to read config.json: {e}")
    return {}

def mp3_to_pcm16_16k_mono(mp3_bytes: bytes) -> bytes:
    """
    Chuyển đổi dữ liệu MP3 stream sang định dạng chuẩn loa thông minh:
    PCM Signed 16-bit Little Endian (S16LE), 16000 Hz, 1 kênh Mono.
    Sử dụng PyAV (FFmpeg C-binding) giải mã trực tiếp trong RAM với độ trễ tối thiểu.
    """
    container = av.open(io.BytesIO(mp3_bytes))
    resampler = av.AudioResampler(format="s16", layout="mono", rate=16000)
    pcm_chunks = []
    for frame in container.decode(audio=0):
        for resampled in resampler.resample(frame):
            pcm_chunks.append(resampled.to_ndarray().tobytes())
    return b"".join(pcm_chunks)


class TTSEngine:
    """
    Module tổng hợp giọng nói (Text-to-Speech Engine) độc lập cho Smart Speaker.
    Tuân thủ quy tắc kiến trúc (Section 18):
      - Hoàn toàn độc lập, không phụ thuộc WebSocket, ESP32, I2S hay Microphone.
      - Giao diện chuẩn hóa: synthesize(text: str) -> bytes
      - Định dạng đầu ra bắt buộc: PCM Signed 16-bit Mono, 16000 Hz.
      - Kiến trúc Dual-Engine: Microsoft Edge Neural TTS (chất lượng cao) + Google TTS Fallback (siêu ổn định).
    """
    def __init__(
        self,
        voice: str = DEFAULT_VOICE,
        rate: str = "+0%",
        sample_rate: int = 16000
    ):
        cfg = load_config()
        tts_cfg = cfg.get("tts", {})

        self.voice = os.environ.get("TTS_VOICE", tts_cfg.get("voice", voice))
        self.rate = os.environ.get("TTS_RATE", tts_cfg.get("rate", rate))
        self.sample_rate = sample_rate

        logger.info(f"TTS Engine initialized with voice='{self.voice}', rate='{self.rate}', sample_rate={self.sample_rate}Hz")

    async def _synthesize_edge_tts_async(self, text: str) -> bytes:
        """Tổng hợp bằng Microsoft Edge Neural TTS (giọng truyền cảm, tự nhiên)"""
        communicate = edge_tts.Communicate(
            text,
            voice=self.voice,
            rate=self.rate
        )
        mp3_buffer = bytearray()
        async for chunk in communicate.stream():
            if chunk["type"] == "audio":
                mp3_buffer.extend(chunk["data"])

        if len(mp3_buffer) == 0:
            raise RuntimeError("Edge TTS returned empty audio.")

        return mp3_to_pcm16_16k_mono(bytes(mp3_buffer))

    def _synthesize_google_tts(self, text: str) -> bytes:
        """Tổng hợp dự phòng bằng Google Translate TTS (siêu tốc, không bao giờ lỗi)"""
        encoded = urllib.parse.quote(text)
        url = f"https://translate.google.com/translate_tts?ie=UTF-8&q={encoded}&tl=vi&client=tw-ob"
        headers = {"User-Agent": "Mozilla/5.0 (Windows NT 10.0; Win64; x64)"}
        with httpx.Client(timeout=8.0) as client:
            res = client.get(url, headers=headers)
            res.raise_for_status()
            return mp3_to_pcm16_16k_mono(res.content)

    def synthesize(self, text: str) -> bytes:
        """
        Giao diện cốt lõi theo Milestone 11:
        synthesize(text: str) -> bytes (PCM S16LE, 16kHz, mono)
        """
        cleaned_text = text.strip()
        if not cleaned_text:
            return b""

        start_t = time.perf_counter()
        engine_used = "Edge TTS"
        pcm_bytes = b""

        # 1. Thử Microsoft Edge Neural TTS trước (giọng đọc hay nhất)
        try:
            pcm_bytes = asyncio.run(self._synthesize_edge_tts_async(cleaned_text))
        except Exception as ex_edge:
            logger.warning(f"Edge TTS notice ({ex_edge}). Switching to Google TTS fallback.")
            # 2. Dự phòng tức thì bằng Google TTS
            try:
                engine_used = "Google TTS"
                pcm_bytes = self._synthesize_google_tts(cleaned_text)
            except Exception as ex_google:
                logger.error(f"Both TTS engines failed: Edge ({ex_edge}), Google ({ex_google})")
                raise

        elapsed = time.perf_counter() - start_t
        sample_count = len(pcm_bytes) // 2
        duration_sec = sample_count / self.sample_rate

        logger.info(
            f"Synthesized TTS in {elapsed:.2f}s ({engine_used}) -> {len(pcm_bytes)} bytes PCM "
            f"({duration_sec:.2f}s audio) for: \"{cleaned_text[:45]}...\""
        )
        return pcm_bytes

    def synthesize_to_wav(self, text: str, output_wav_path: Optional[str] = None) -> Tuple[bytes, str]:
        """
        Tổng hợp giọng nói và xuất file WAV chuẩn 16kHz mono để người dùng nghe nghiệm thu chất lượng.
        """
        pcm_bytes = self.synthesize(text)
        if not output_wav_path:
            timestamp = time.strftime("%Y%m%d_%H%M%S")
            output_wav_path = os.path.join(SESSIONS_DIR, f"tts_{timestamp}.wav")

        with wave.open(output_wav_path, "wb") as wf:
            wf.setnchannels(1)      # Mono
            wf.setsampwidth(2)     # 16-bit (Signed LE)
            wf.setframerate(self.sample_rate) # 16000 Hz
            wf.writeframes(pcm_bytes)

        logger.info(f"Saved TTS WAV verification file: {output_wav_path}")
        return pcm_bytes, output_wav_path


# Singleton instance
_default_tts_engine: Optional[TTSEngine] = None

def get_tts_engine() -> TTSEngine:
    global _default_tts_engine
    if _default_tts_engine is None:
        _default_tts_engine = TTSEngine()
    return _default_tts_engine

def synthesize(text: str) -> bytes:
    """
    Hàm interface chuẩn theo Milestone 11:
    synthesize(text) -> bytes (PCM S16LE, 16000Hz, Mono)
    """
    engine = get_tts_engine()
    return engine.synthesize(text)


if __name__ == "__main__":
    logging.basicConfig(
        level=logging.INFO,
        format="%(asctime)s [%(levelname)s] %(message)s",
        datefmt="%H:%M:%S"
    )

    test_samples = [
        "Xin chào bạn! Tôi là trợ lý ảo loa thông minh ESP32.",
        "Hôm nay thời tiết Hà Nội rất mát mẻ, nhiệt độ khoảng 25 đến 30 độ C bạn nhé.",
        "Đỉnh Lùng Cúng cao 2913 mét ở Yên Bái, cung leo 2 ngày 1 đêm rất đẹp với biển mây."
    ]

    print("\n" + "=" * 60)
    print("   TESTING MILESTONE 11: TTS ENGINE INDEPENDENT TEST")
    print("=" * 60)

    engine = get_tts_engine()
    for idx, sentence in enumerate(test_samples, start=1):
        print(f"\n[{idx}] Synthesizing: \"{sentence}\"")
        wav_file = os.path.join(SESSIONS_DIR, f"verify_m11_sample_{idx}.wav")
        pcm, path = engine.synthesize_to_wav(sentence, wav_file)
        sample_count = len(pcm) // 2
        print(f"    -> PCM Bytes : {len(pcm)} bytes")
        print(f"    -> Samples   : {sample_count}")
        print(f"    -> Duration  : {sample_count / 16000:.2f} seconds")
        print(f"    -> Saved WAV : {path}")

    print("\n" + "=" * 60)
    print("   TTS ENGINE TEST COMPLETED SUCCESSFULLY!")
    print("=" * 60 + "\n")
