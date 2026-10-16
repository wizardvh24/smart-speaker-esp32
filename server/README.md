# Smart Speaker AI Server (Python Backend)

Hệ thống máy chủ trí tuệ nhân tạo (AI Server) cho Loa thông minh ESP32-S3. Server tiếp nhận luồng âm thanh PCM 16kHz trực tiếp từ micro ESP32 qua WebSocket, xử lý ngắt câu thời gian thực (VAD), chuyển giọng nói thành văn bản (STT), sinh câu trả lời bằng mô hình ngôn ngữ lớn (LLM), tổng hợp giọng nói (TTS) và truyền ngược dữ liệu âm thanh về loa phát của ESP32.

---

## 1. Kiến trúc hệ thống AI Pipeline

```text
       ESP32-S3 (Client)                          PC Python Server (ws://0.0.0.0:8765)
┌──────────────────────────────┐              ┌──────────────────────────────────────────────┐
│  INMP441 Mic (16kHz Mono)    │              │  WebSocket Async Event Loop (websockets)    │
│            │                 │              │                      │                       │
│  PCM Frames (640B / 20ms)    │───Uplink────►│  Real-time RMS VAD (Auto End-of-Speech)      │
│                              │              │                      │                       │
│                              │              │  faster-whisper STT (OpenAI Whisper + Silero)│
│                              │              │                      │                       │
│                              │              │  LLM Engine (Ollama / Google Gemini / OpenAI)│
│                              │              │                      │                       │
│                              │              │  TTS Engine (Microsoft Edge-TTS Neural)     │
│                              │              │                      │                       │
│  MAX98357A I2S Loa (Phát âm) ◄──Downlink────│  Audio Downlink Streamer (Burst + Pacing)    │
└──────────────────────────────┘              └──────────────────────────────────────────────┘
```

---

## 2. Công nghệ & Thư viện sử dụng

| Thành phần | Thư viện / Công cụ | Mô tả kỹ thuật |
| :--- | :--- | :--- |
| **Môi trường** | **Python 3.10 — 3.14** | Môi trường runtime chính trên Windows / Linux / macOS. |
| **Giao thức Mạng** | `websockets` | Thư viện WebSocket bất đồng bộ (asyncio), độ trễ thấp, throughput > 150 KB/s. |
| **Xử lý Tín hiệu** | `numpy`, `av`, `wave` | Tính RMS, Peak, khử nhiễu khởi động, phân mảnh gói PCM 16-bit. |
| **Nhận diện giọng nói (STT)**| `faster-whisper` | Triển khai mô hình Whisper trên CTranslate2, chạy cực nhanh trên CPU/GPU, tích hợp Silero VAD lọc khoảng lặng. |
| **Trí tuệ nhân tạo (LLM)** | **Ollama** hoặc **Google Gemini** | Mặc định dùng `qwen2.5:1.5b` chạy offline cục bộ trên máy, hoặc gọi Gemini 1.5/2.0 qua API. |
| **Tổng hợp tiếng nói (TTS)** | `edge-tts` | Giọng nói trí tuệ nhân tạo mượt mà (Hoài My, Nam Minh), hỗ trợ tùy chỉnh tốc độ, cao độ, âm lượng. |

---

## 3. Hướng dẫn Cài đặt & Khởi chạy (Dành cho người mới)

### Bước 1: Chuẩn bị môi trường Python
Khuyến nghị tạo môi trường ảo (Virtual Environment) để quản lý độc lập các thư viện:

```powershell
# Di chuyển vào thư mục server
cd server

# Tạo môi trường ảo
python -m venv venv

# Kích hoạt môi trường ảo (Windows PowerShell)
.\venv\Scripts\activate

# Cập nhật pip và cài đặt thư viện
pip install --upgrade pip
pip install -r requirements.txt
```

### Bước 2: Cài đặt LLM Backend (Tùy chọn)

#### Cách A: Chạy mô hình Offline bằng Ollama (Khuyên dùng - Không cần Internet)
1. Tải và cài đặt Ollama từ: [https://ollama.com](https://ollama.com)
2. Tải mô hình Qwen 2.5 (chạy nhẹ và thông minh, hỗ trợ tiếng Việt rất tốt):
   ```powershell
   ollama pull qwen2.5:1.5b
   ```
3. Khởi động Ollama (mặc định chạy tại `http://localhost:11434`).

#### Cách B: Dùng Google Gemini API (Nếu máy cấu hình thấp)
1. Lấy API Key miễn phí tại: [Google AI Studio](https://aistudio.google.com/)
2. Mở file [config.json](file:///c:/Users/zcaub/smart-speaker-esp32/server/config.json), đổi `"llm_backend": "api"` và điền `api_key`.

### Bước 3: Khởi động Server
```powershell
python app.py
```
Hoặc nháy đúp chuột vào file `run_server.bat` trên Windows.

Server sẽ hiển thị log thông báo sẵn sàng lắng nghe trên cổng `8765`:
```text
==================================================
   SMART SPEAKER AI WEBSOCKET SERVER STARTED
==================================================
Listening on: ws://0.0.0.0:8765
LLM Engine  : ollama (model: qwen2.5:1.5b)
STT Engine  : faster-whisper (model: small, lang: vi)
TTS Engine  : edge-tts (voice: vi-VN-HoaiMyNeural)
==================================================
```

---

## 4. Hướng dẫn Tùy biến (Customization Guide)

Mọi cấu hình đều được tập trung trong file [config.json](file:///c:/Users/zcaub/smart-speaker-esp32/server/config.json) hoặc biến môi trường:

```json
{
  "comment_guide": "Cấu hình AI cho Smart Speaker",
  "llm_backend": "ollama",
  "ollama": {
    "base_url": "http://localhost:11434",
    "model": "qwen2.5:1.5b"
  },
  "api": {
    "provider": "gemini",
    "base_url": "https://generativelanguage.googleapis.com/v1beta",
    "api_key": "YOUR_GEMINI_API_KEY",
    "model": "gemini-1.5-flash"
  },
  "stt": {
    "model": "small"
  }
}
```

### 1. Tùy biến mô hình STT (Speech-to-Text)
Tại `server/stt/stt_engine.py`:
- **Đổi kích thước mô hình**: Chỉnh trong `config.json` hoặc biến môi trường `STT_MODEL`:
  - `tiny` / `base`: Tốc độ cực nhanh (10-30ms), độ chính xác cơ bản.
  - `small` (mặc định): Cân bằng hoàn hảo giữa tốc độ (50-100ms trên CPU) và độ chính xác tiếng Việt.
  - `medium`: Chuẩn xác tối đa, cần máy có RAM $\ge 8\text{GB}$ hoặc GPU.
- **Bổ sung từ vựng chuyên ngành / câu lệnh nhà thông minh**:
  Mở [stt_engine.py](file:///c:/Users/zcaub/smart-speaker-esp32/server/stt/stt_engine.py), sửa biến `DEFAULT_INITIAL_PROMPT`. Ví dụ thêm tên riêng thiết bị, tên phòng, công thức toán học.

### 2. Tùy biến nhân vật & Giọng điệu của AI (System Prompt)
Mở [server/llm/llm_engine.py](file:///c:/Users/zcaub/smart-speaker-esp32/server/llm/llm_engine.py), sửa chuỗi `DEFAULT_SYSTEM_PROMPT`:
- Định hình tính cách: Thân thiện, hài hước, ngắn gọn súc tích (rất quan trọng vì câu trả lời sẽ được phát ra loa).
- Quy định độ dài câu trả lời: Nên giới hạn AI trả lời dưới 3-4 câu ngắn để người nghe không bị sốt ruột.

### 3. Tùy biến Giọng đọc phát ra Loa (TTS)
Mở [server/tts/tts_engine.py](file:///c:/Users/zcaub/smart-speaker-esp32/server/tts/tts_engine.py):
- **Đổi giọng Nam / Nữ**:
  - Giọng nữ miền Bắc: `vi-VN-HoaiMyNeural` (mặc định, ngọt ngào, truyền cảm).
  - Giọng nam miền Nam: `vi-VN-NamMinhNeural` (trầm ấm, rõ nét).
- **Điều chỉnh tốc độ & cao độ**:
  - `rate = "+10%"`: Nói nhanh hơn 10%.
  - `pitch = "+0Hz"`: Tông giọng tự nhiên.
  - `volume = "+0%"`: Âm lượng gốc.

### 4. Tinh chỉnh thuật toán Tự động ngắt câu (Auto VAD)
Trong [server/app.py](file:///c:/Users/zcaub/smart-speaker-esp32/server/app.py):
- `consecutive_speech_chunks >= 3`: Cần ít nhất 3 frame (~150ms) có tiếng nói mới xác nhận bắt đầu nói (chống tiếng bụp/click ngẫu nhiên).
- `vad_silence_sec >= 1.3`: Khoảng lặng sau khi nói xong (1.3 giây) để chốt câu hỏi và kích hoạt STT.
- `session_audio_sec >= 2.2`: Thời gian tối thiểu của một phiên (tránh ngắt sớm khi người dùng chưa kịp nói).

---

## 5. Đặc tả Giao thức WebSocket (ESP32 <-> Server)

Mọi gói tin điều khiển dùng JSON, gói tin âm thanh dùng Binary PCM.

### Chiều ESP32 -> Server (Uplink):
1. `{"type": "session_start", ...}`: Bắt tay khi ESP32 khởi động.
2. `{"type": "ping"}`: Giữ kết nối mỗi 20 giây.
3. `{"type": "audio_start", "sample_rate": 16000, "channels": 1, "format": "pcm_s16le"}`: Bắt đầu thu âm.
4. **Binary Frames (1280B - 3200B)**: Luồng dữ liệu âm thanh micro PCM Signed 16-bit 16kHz Mono.
5. `{"type": "audio_end"}`: Báo hiệu kết thúc thu âm (khi người dùng bấm nút hoặc Server ra lệnh VAD).

### Chiều Server -> ESP32 (Downlink):
1. `{"type": "session_ack"}` / `{"type": "pong"}`: Phản hồi bắt tay mạng.
2. `{"type": "stop_recording", "reason": "vad_silence"}`: Lệnh yêu cầu ESP32 dừng thu khi người dùng dứt lời.
3. `{"type": "stt_result", "text": "..."}`: Trả về văn bản đã nhận diện.
4. `{"type": "llm_result", "text": "..."}`: Trả về câu trả lời của AI.
5. `{"type": "audio_downlink_start", "total_bytes": N, ...}`: Báo hiệu chuẩn bị phát loa.
6. **Binary Frames (640B / 20ms)**: Luồng âm thanh câu trả lời từ TTS truyền xuống loa MAX98357A.
7. `{"type": "audio_downlink_end"}`: Báo hiệu hoàn tất phát âm thanh.

---

## 6. Xử lý sự cố thường gặp (Troubleshooting)

1. **ESP32 không kết nối được WebSocket**:
   - Kiểm tra PC và ESP32 có cùng kết nối vào một mạng Wi-Fi không.
   - Kiểm tra địa chỉ IP của PC: Mở terminal gõ `ipconfig` (IPv4). Nếu IP đổi, hãy cập nhật vào `main/network/websocket_client.h`.
   - **Tường lửa Windows (Windows Defender Firewall)**: Vào Control Panel $\rightarrow$ Windows Defender Firewall $\rightarrow$ Cho phép Python qua tường lửa (Private Network).
2. **STT Whisper nhận diện chậm trên CPU**:
   - Trong `config.json`, chuyển model STT từ `small` về `base` hoặc `tiny` để tăng tốc gấp 3-4 lần.
3. **Mô hình Ollama không phản hồi**:
   - Kiểm tra dịch vụ Ollama đang chạy: Mở trình duyệt vào `http://localhost:11434`, nếu hiện dòng chữ *"Ollama is running"* là thành công.
