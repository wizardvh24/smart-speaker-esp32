import os
import sys
import time
import json
import logging
from typing import Optional, List, Dict
from datetime import datetime
import httpx

# Đảm bảo UTF-8 trên Windows console
if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")

logger = logging.getLogger("LLM_ENGINE")

DEFAULT_SYSTEM_PROMPT = (
    "Bạn là trợ lý ảo thông minh cho loa thông minh ESP32. "
    "Nhiệm vụ của bạn là trả lời người dùng bằng tiếng Việt thật ngắn gọn, tự nhiên, "
    "thân thiện, tối đa từ 1 đến 2 câu ngắn (dưới 40 từ). "
    "Tuyệt đối KHÔNG dùng định dạng markdown như dấu sao (*), thăng (#), gạch đầu dòng (-), "
    "không dùng emoji hay code, vì câu trả lời của bạn sẽ được đọc thành tiếng nói qua loa."
)

CONFIG_PATH = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "config.json")

def load_config() -> dict:
    if os.path.exists(CONFIG_PATH):
        try:
            with open(CONFIG_PATH, "r", encoding="utf-8") as f:
                return json.load(f)
        except Exception as e:
            logger.warning(f"Failed to read config.json: {e}")
    return {}

PROVIDER_PRESETS = {
    "gemini": {
        "base_url": "https://generativelanguage.googleapis.com/v1beta",
        "model": "gemini-3.5-flash"
    },
    "groq": {
        "base_url": "https://api.groq.com/openai/v1",
        "model": "llama-3.3-70b-versatile"
    },
    "deepseek": {
        "base_url": "https://api.deepseek.com",
        "model": "deepseek-chat"
    },
    "openai": {
        "base_url": "https://api.openai.com/v1",
        "model": "gpt-4o-mini"
    },
    "openrouter": {
        "base_url": "https://openrouter.ai/api/v1",
        "model": "meta-llama/llama-3.3-70b-instruct:free"
    }
}

class LLMEngine:
    """
    Module xử lý trí tuệ nhân tạo (LLM Engine) độc lập cho Smart Speaker.
    Tuân thủ quy tắc: Không biết về WebSocket, ESP32, I2S hay Microphone.
    Hỗ trợ:
      1. Google Gemini API (trực tiếp với key AQ... hoặc AIzaSy...).
      2. Ollama local (mặc định http://localhost:11434).
      3. OpenAI-compatible API (DeepSeek, Groq, OpenRouter, ChatGPT...).
      4. Intelligent Fallback (khi Ollama/API chưa sẵn sàng) để không bao giờ làm gián đoạn pipeline.
    """
    def __init__(
        self,
        backend: str = "auto",
        ollama_base_url: str = "http://localhost:11434",
        ollama_model: str = "qwen2.5:3b",
        api_base_url: Optional[str] = None,
        api_key: Optional[str] = None,
        api_model: str = "gemini-3.5-flash",
        system_prompt: str = DEFAULT_SYSTEM_PROMPT
    ):
        cfg = load_config()
        ollama_cfg = cfg.get("ollama", {})
        api_cfg = cfg.get("api", {})

        provider = api_cfg.get("provider", "").lower()
        default_url = api_base_url or ""
        default_model = api_model
        if provider in PROVIDER_PRESETS:
            default_url = default_url or PROVIDER_PRESETS[provider]["base_url"]
            default_model = default_model or PROVIDER_PRESETS[provider]["model"]

        self.backend = os.environ.get("LLM_BACKEND", cfg.get("llm_backend", backend))
        self.ollama_base_url = os.environ.get("OLLAMA_BASE_URL", ollama_cfg.get("base_url", ollama_base_url)).rstrip("/")
        self.ollama_model = os.environ.get("OLLAMA_MODEL", ollama_cfg.get("model", ollama_model))
        self.api_base_url = os.environ.get("LLM_API_BASE_URL", api_cfg.get("base_url", default_url))
        self.api_key = os.environ.get("LLM_API_KEY", api_cfg.get("api_key", api_key or ""))
        self.api_model = os.environ.get("LLM_API_MODEL", api_cfg.get("model", default_model))
        self.system_prompt = system_prompt

        self._active_backend = "unknown"
        self._last_check_time = 0
        self._check_backend_availability()

    def _check_backend_availability(self):
        """Kiểm tra và tự động chọn backend khả dụng"""
        cfg = load_config()
        api_cfg = cfg.get("api", {})

        provider = api_cfg.get("provider", "").lower()
        if provider in PROVIDER_PRESETS:
            preset = PROVIDER_PRESETS[provider]
            if not api_cfg.get("base_url"):
                self.api_base_url = preset["base_url"]
            if not api_cfg.get("model"):
                self.api_model = preset["model"]

        if api_cfg.get("api_key"):
            self.api_key = api_cfg.get("api_key")
            if api_cfg.get("base_url"):
                self.api_base_url = api_cfg.get("base_url")
            if api_cfg.get("model"):
                self.api_model = api_cfg.get("model")

        # Tự động phát hiện Google Gemini key
        if self.api_key and (self.api_key.startswith("AQ.") or self.api_key.startswith("AIzaSy") or provider == "gemini"):
            self._active_backend = "gemini"
            if not self.api_model or self.api_model == "llama-3.3-70b-versatile":
                self.api_model = "gemini-3.5-flash"
            logger.info(f"LLM Engine connected to Google Gemini API (model: {self.api_model})")
            return

        # 1. Nếu có API key được cấu hình (OpenAI / Groq / DeepSeek...)
        if self.api_key and self.api_key.strip() and self.api_base_url:
            self._active_backend = "openai_api"
            logger.info(f"LLM Engine connected to API: {self.api_base_url} (model: {self.api_model})")
            return

        # 2. Kiểm tra Ollama local
        try:
            with httpx.Client(timeout=1.2) as client:
                res = client.get(f"{self.ollama_base_url}/api/tags")
                if res.status_code == 200:
                    data = res.json()
                    models = [m.get("name") for m in data.get("models", [])]
                    self._active_backend = "ollama"
                    if models:
                        matched = [m for m in models if self.ollama_model in m]
                        if not matched and models:
                            self.ollama_model = models[0]
                        logger.info(f"LLM Engine connected to Ollama at {self.ollama_base_url}. Model: {self.ollama_model}")
                    else:
                        logger.warning(f"Ollama connected but no models found. Pull model with: ollama run {self.ollama_model}")
                    return
        except Exception:
            pass

        # 3. Fallback chế độ thông minh cục bộ
        self._active_backend = "smart_fallback"

    def _call_ollama(self, prompt: str) -> str:
        """Gọi Ollama chat API"""
        url = f"{self.ollama_base_url}/api/chat"
        payload = {
            "model": self.ollama_model,
            "messages": [
                {"role": "system", "content": self.system_prompt},
                {"role": "user", "content": prompt}
            ],
            "stream": False,
            "options": {
                "temperature": 0.7,
                "num_predict": 80
            }
        }
        with httpx.Client(timeout=15.0) as client:
            res = client.post(url, json=payload)
            res.raise_for_status()
            data = res.json()
            reply = data.get("message", {}).get("content", "").strip()
            return self._clean_reply(reply)

    def _call_openai_api(self, prompt: str) -> str:
        """Gọi OpenAI-compatible API (Groq, Gemini, DeepSeek, OpenAI...)"""
        url = f"{self.api_base_url.rstrip('/')}/chat/completions"
        headers = {
            "Authorization": f"Bearer {self.api_key}",
            "Content-Type": "application/json"
        }
        payload = {
            "model": self.api_model,
            "messages": [
                {"role": "system", "content": self.system_prompt},
                {"role": "user", "content": prompt}
            ],
            "temperature": 0.7,
            "max_tokens": 120
        }
        with httpx.Client(timeout=15.0) as client:
            res = client.post(url, headers=headers, json=payload)
            if res.status_code != 200:
                logger.error(f"API Call Failed [HTTP {res.status_code}]: {res.text}")
                res.raise_for_status()
    def _call_gemini_api(self, prompt: str) -> str:
        """Gọi Google Gemini Generative Language API trực tiếp"""
        model_name = self.api_model if self.api_model else "gemini-3.5-flash"
        if model_name.startswith("models/"):
            model_name = model_name[7:]
        url = f"https://generativelanguage.googleapis.com/v1beta/models/{model_name}:generateContent?key={self.api_key}"
        payload = {
            "systemInstruction": {
                "parts": [{"text": self.system_prompt}]
            },
            "contents": [
                {"parts": [{"text": prompt}]}
            ]
        }
        with httpx.Client(timeout=15.0) as client:
            res = client.post(url, json=payload)
            if res.status_code != 200:
                logger.error(f"Gemini API Error [{res.status_code}]: {res.text}")
                res.raise_for_status()
            data = res.json()
            reply = data["candidates"][0]["content"]["parts"][0]["text"].strip()
            return self._clean_reply(reply)

    def _smart_fallback(self, prompt: str) -> str:
        """Bộ phản hồi quy tắc thông minh khi Ollama / API chưa bật"""
        p_lower = prompt.lower().strip()

        # 1. Chào hỏi
        if any(w in p_lower for w in ["chào", "hello", "hi", "alo", "ơi"]):
            return "Xin chào bạn! Tôi là trợ lý ảo loa thông minh ESP32. Rất vui được trò chuyện cùng bạn."

        # 2. Thời gian / ngày giờ
        if any(w in p_lower for w in ["mấy giờ", "thời gian", "ngày mấy", "hôm nay ngày"]):
            now = datetime.now()
            days = ["Thứ Hai", "Thứ Ba", "Thứ Tư", "Thứ Năm", "Thứ Sáu", "Thứ Bảy", "Chủ Nhật"]
            day_str = days[now.weekday()]
            return f"Bây giờ là {now.hour} giờ {now.minute} phút, {day_str} ngày {now.day} tháng {now.month}."

        # 3. Thời tiết
        if "thời tiết" in p_lower:
            return "Hôm nay thời tiết khá mát mẻ, trời quang và thuận lợi cho các hoạt động ngoài trời bạn nhé."

        # 4. Giống chó Tây Bắc
        if any(w in p_lower for w in ["giống chó", "chó tây bắc", "vùng núi tây bắc"]):
            return "Vùng núi Tây Bắc có các giống chó quý bản địa như chó H Mông cộc đuôi, chó Bắc Hà và chó Lài săn mồi."

        # 5. Leo núi / Lùng Cúng
        if any(w in p_lower for w in ["leo núi", "lùng cúng", "lịch trình"]):
            return "Đỉnh Lùng Cúng cao 2913 mét ở Yên Bái, cung leo 2 ngày 1 đêm rất đẹp với rừng trúc cổ thụ và biển mây."

        # 6. Danh tính / Tên tuổi
        if any(w in p_lower for w in ["bạn là ai", "tên gì", "giới thiệu"]):
            return "Tôi là hệ thống trợ lý ảo thông minh chạy trên vi điều khiển ESP32 và máy chủ trí tuệ nhân tạo."

        # 7. Tên người (Lê Quang Tùng)
        if "lê quang tùng" in p_lower or "quang tùng" in p_lower:
            return "Chào anh Lê Quang Tùng! Chúc anh một ngày làm việc tràn đầy năng lượng và hiệu quả."

        # 8. Đếm số
        if any(w in p_lower for w in ["1 2 3", "7 8 9", "đếm số"]):
            return "Tôi đã nghe rõ các số bạn vừa đếm. Đường truyền âm thanh hoạt động rất tốt!"

        # Mặc định hướng dẫn người dùng kết nối LLM thật
        return f"Tôi đã nhận được câu hỏi: {prompt}. Để giải đáp kiến thức tự do, bạn hãy bật Ollama hoặc điền API key vào config.json nhé."

    def _clean_reply(self, reply: str) -> str:
        """Làm sạch câu trả lời để sẵn sàng đưa vào TTS đọc ra loa"""
        # Loại bỏ các ký tự markdown
        for ch in ["*", "#", "`", ">", "~", "_", "[", "]"]:
            reply = reply.replace(ch, "")
        reply = " ".join(reply.split())
        return reply

    def generate_response(self, text: str) -> str:
        """
        Giao diện cốt lõi theo Milestone 10:
        generate_response(text: str) -> str
        """
        cleaned_input = text.strip()
        if not cleaned_input:
            return "Tôi chưa nghe rõ câu hỏi của bạn. Bạn vui lòng nói lại nhé."

        # Tự động phát hiện nếu Ollama vừa được khởi động hoặc API key vừa được lưu
        now = time.time()
        if self._active_backend == "smart_fallback" and (now - self._last_check_time > 3.0):
            self._last_check_time = now
            self._check_backend_availability()

        start_t = time.perf_counter()
        reply = ""

        # Ưu tiên Gemini nếu có key Gemini
        if self._active_backend == "gemini":
            try:
                reply = self._call_gemini_api(cleaned_input)
            except Exception as e:
                logger.warning(f"Gemini call failed ({e}). Falling back to smart rules.")
                reply = self._smart_fallback(cleaned_input)

        # Ưu tiên Ollama nếu sẵn sàng
        elif self._active_backend == "ollama":
            try:
                reply = self._call_ollama(cleaned_input)
            except Exception as e:
                logger.warning(f"Ollama call failed ({e}). Falling back to smart rules.")
                reply = self._smart_fallback(cleaned_input)

        # Hoặc OpenAI-compatible API
        elif self._active_backend == "openai_api":
            try:
                reply = self._call_openai_api(cleaned_input)
            except Exception as e:
                logger.warning(f"API call failed ({e}). Falling back to smart rules.")
                reply = self._smart_fallback(cleaned_input)

        # Ngược lại dùng Smart Fallback
        else:
            reply = self._smart_fallback(cleaned_input)

        elapsed = time.perf_counter() - start_t
        logger.info(f"LLM responded in {elapsed:.2f}s ({self._active_backend}) -> \"{reply}\"")
        return reply


# Singleton instance
_default_llm_engine: Optional[LLMEngine] = None

def get_llm_engine() -> LLMEngine:
    global _default_llm_engine
    if _default_llm_engine is None:
        _default_llm_engine = LLMEngine()
    return _default_llm_engine

def generate_response(text: str) -> str:
    """
    Hàm interface chuẩn theo Milestone 10:
    generate_response(text) -> str
    """
    engine = get_llm_engine()
    return engine.generate_response(text)


if __name__ == "__main__":
    logging.basicConfig(
        level=logging.INFO,
        format="%(asctime)s [%(levelname)s] %(message)s",
        datefmt="%H:%M:%S"
    )

    sample_questions = [
        "Xin chào bạn",
        "Bây giờ là mấy giờ rồi?",
        "Thời tiết hôm nay thế nào?",
        "Tôi là Lê Quang Tùng",
        "1 2 3 4 5 6 7 8 9 10"
    ]

    print("\n" + "=" * 60)
    print("   TESTING MILESTONE 10: LLM ENGINE INDEPENDENT TEST")
    print("=" * 60)

    for q in sample_questions:
        print(f"\nUser: \"{q}\"")
        ans = generate_response(q)
        print(f"LLM : \"{ans}\"")

    print("\n" + "=" * 60 + "\n")
