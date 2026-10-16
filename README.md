# Dự án Loa Thông Minh ESP32-S3 (Smart Speaker ESP32)

Dự án nghiên cứu và phát triển thiết bị **Loa Thông Minh Trí Tuệ Nhân Tạo (AI Voice Assistant)** dựa trên vi điều khiển **ESP32-S3**, micro thu âm số MEMS **INMP441**, mạch khuếch đại giải mã âm thanh số **MAX98357A** và máy chủ suy luận AI cục bộ (Local PC Server).

Hệ thống hỗ trợ đàm thoại 2 chiều liên tục: Người dùng trò chuyện tự nhiên bằng tiếng Việt $\rightarrow$ Loa gửi luồng âm thanh trực tiếp lên Server $\rightarrow$ AI nhận dạng (STT), suy nghĩ (LLM), tổng hợp giọng nói (TTS) $\rightarrow$ Truyền luồng âm thanh ngược lại để phát ra loa tức thì với độ trễ thấp.

---

## 1. Sơ đồ Kiến trúc Toàn diện

```text
 ┌─────────────────────────────────────────────────────────────────────────────┐
 │                             PHẦN CỨNG ESP32-S3                              │
 │                                                                             │
 │  ┌──────────────┐         ┌────────────────────────┐         ┌───────────┐  │
 │  │ Micro MEMS   │         │  ESP32-S3 (N16R8)       │         │ Loa 3W    │  │
 │  │ INMP441      │──I2S RX►│  - I2S RX/TX Driver    │──I2S TX►│ MAX98357A │  │
 │  └──────────────┘ (GPIO   │  - 64KB RingBuffer     │ (GPIO   └───────────┘  │
 │                   4,5,6)  │  - FreeRTOS Multitask  │  7,8,9)                │
 │                           │  - Push-to-Talk (GPIO0)│                        │
 │                           └───────────┬────────────┘                        │
 └───────────────────────────────────────┼─────────────────────────────────────┘
                                         │ Wi-Fi LAN (WebSocket TCP/IP)
                                         ▼
 ┌─────────────────────────────────────────────────────────────────────────────┐
 │                         AI LOCAL SERVER (PYTHON PC)                         │
 │                                                                             │
 │  ┌───────────────────────────────────────────────────────────────────────┐  │
 │  │ WebSocket Server (ws://0.0.0.0:8765)                                  │  │
 │  │  ├── 1. Auto VAD: Phát hiện dứt câu nói thời gian thực                │  │
 │  │  ├── 2. STT Engine: faster-whisper (Mô hình Whisper tiếng Việt)       │  │
 │  │  ├── 3. LLM Engine: Ollama (Qwen 2.5) hoặc Google Gemini API          │  │
 │  │  ├── 4. TTS Engine: Microsoft Edge-TTS (Giọng Hoài My / Nam Minh)     │  │
 │  │  └── 5. Audio Downlink: Stream PCM 20ms về ESP32 phát ra loa         │  │
 │  └───────────────────────────────────────────────────────────────────────┘  │
 └─────────────────────────────────────────────────────────────────────────────┘
```

---

## 2. Danh mục Phần cứng & Sơ đồ Nối dây (Hardware Pinout)

### Thiết bị sử dụng:
1. **Kit ESP32-S3**: Phiên bản ESP32-S3-WROOM-1 (N16R8: 16MB Flash, 8MB PSRAM).
2. **Microphone**: Module micro số MEMS INMP441 (chuẩn I2S).
3. **Module Loa**: Mạch giải mã & công suất I2S DAC MAX98357A (3W Mono).
4. **Loa ngoài**: Loa toàn dải $4\,\Omega\text{ / }3\text{W}$ hoặc $8\,\Omega$.
5. **Nút bấm**: Tận dụng nút **BOOT (GPIO 0)** có sẵn trên kit.

### Bảng sơ đồ nối chân (Được cấu hình tại [main/board/board_pins.h](file:///c:/Users/zcaub/smart-speaker-esp32/main/board/board_pins.h)):

| Thiết bị | Chân Module | Chân ESP32-S3 | Chức năng | Ghi chú quan trọng |
| :--- | :--- | :--- | :--- | :--- |
| **INMP441** | **VDD** | **3V3** | Nguồn 3.3V | Cấp nguồn ổn định từ chân 3V3 của kit |
| | **GND** | **GND** | Mass chung | Nối mass chung hệ thống |
| | **SD** | **GPIO 6** | I2S Data In | Dữ liệu âm thanh từ micro vào ESP32 |
| | **SCK / BCLK** | **GPIO 4** | I2S Serial Clock | Xung clock lấy mẫu |
| | **WS / LRCL** | **GPIO 5** | I2S Word Select | Chuyển đổi khung âm thanh |
| | **L/R** | **GND** | Chọn kênh Left | Nối GND để chọn kênh Trái (Hardware Mono) |
| **MAX98357A**| **VIN** | **5V (VBUS)** | Nguồn nuôi công suất | Khuyên dùng 5V từ cổng USB để loa to và trong |
| | **GND** | **GND** | Mass chung | Nối chung mass với ESP32 và INMP441 |
| | **DIN** | **GPIO 9** | I2S Data Out | Dữ liệu âm thanh từ ESP32 ra loa |
| | **BCLK** | **GPIO 7** | I2S Bit Clock | Tín hiệu clock bit I2S |
| | **LRC / WS** | **GPIO 8** | I2S Word Select | Tín hiệu chọn kênh trái/phải |
| | **GAIN** | Để hở (Floating) | Cấu hình Gain | Mặc định 9dB hoặc nối 100k lên 5V để tăng âm lượng |
| | **SD_MODE**| Để hở (Floating) | Kênh phát | Driver đã tự động replicate mono ra cả 2 kênh |
| **Nút bấm** | **BOOT Button**| **GPIO 0** | Push-to-Talk | Nút có sẵn trên board, đã bật nội trở kéo lên |

---

## 3. Cấu trúc Thư mục Dự án

```text
smart-speaker-esp32/
├── CMakeLists.txt                # Cấu hình dự án ESP-IDF gốc
├── sdkconfig                     # Cấu hình kernel FreeRTOS, bộ nhớ, phân vùng
├── milstone_description.md       # Báo cáo chi tiết kỹ thuật từng Milestone (M1 - M14)
├── document/                     # Tài liệu kiến trúc và kế hoạch phát triển (V1, Vika KWS)
│   ├── plan_v1.md
│   ├── plan_milstone.md
│   └── Vika_plan.md              # Kế hoạch phát triển Edge AI Wake Word ViKa
├── main/                         # MÃ NGUỒN FIRMWARE ESP32
│   ├── main.c                    # Điểm khởi đầu hệ thống (app_main)
│   ├── CMakeLists.txt            # Đăng ký các module C và component
│   ├── idf_component.yml         # Khai báo dependency (esp_websocket_client)
│   ├── board/
│   │   ├── board_pins.h          # Định nghĩa chân GPIO tập trung
│   │   ├── user_button.h/.c      # Driver nút bấm BOOT (GPIO 0) chống rung 50ms
│   ├── audio/
│   │   ├── audio_input.h/.c      # Driver micro INMP441 (I2S RX, HPF 80Hz, gain x5)
│   │   ├── audio_output.h/.c     # Driver loa MAX98357A (I2S TX, âm báo chime & ting)
│   ├── network/
│   │   ├── wifi_manager.h/.c     # Kết nối Wi-Fi Station mode, auto reconnect
│   │   ├── websocket_client.h/.c # Kết nối WebSocket lên AI Server (JSON + Binary)
│   └── app/
│       ├── voice_session.h/.c    # Điều phối phiên hội thoại, RingBuffer 64KB, Barge-in
└── server/                       # MÃ NGUỒN AI SERVER (PYTHON)
    ├── app.py                    # WebSocket server chính, VAD, điều phối pipeline
    ├── config.json               # Cấu hình AI: LLM, STT, TTS
    ├── requirements.txt          # Danh sách thư viện Python
    ├── run_server.bat            # Script khởi động nhanh server trên Windows
    ├── stt/                      # Module nhận dạng giọng nói (faster-whisper)
    ├── llm/                      # Module trí tuệ nhân tạo (Ollama / Gemini)
    ├── tts/                      # Module tổng hợp tiếng nói (Edge-TTS)
    └── sessions/                 # Thư mục lưu file ghi âm WAV để kiểm thử chất lượng
```

---

## 4. Hướng dẫn Cài đặt & Nạp Firmware (Dành cho người mới)

### Bước 1: Cài đặt Công cụ Lập trình ESP-IDF
1. Tải và cài đặt **ESP-IDF v6.0** (hoặc v5.3+) từ trang chủ Espressif: [ESP-IDF Tools Installer](https://dl.espressif.com/dl/esp-idf/).
2. Hoặc sử dụng Visual Studio Code và cài extension **ESP-IDF** chính thức.

### Bước 2: Cấu hình Mạng Wi-Fi & Địa chỉ Server
Trước khi biên dịch, bạn cần cấu hình thông tin Wi-Fi nhà bạn và địa chỉ IP của máy tính chạy server:

1. **Cấu hình Wi-Fi**: Mở file [main/network/wifi_manager.c](file:///c:/Users/zcaub/smart-speaker-esp32/main/network/wifi_manager.c) (dòng 18-19):
   ```c
   #define WIFI_SSID       "Ten_Wifi_Nha_Ban"
   #define WIFI_PASSWORD   "Mat_Khau_Wifi"
   ```
2. **Cấu hình Địa chỉ IP Server**: Mở file [main/network/websocket_client.h](file:///c:/Users/zcaub/smart-speaker-esp32/main/network/websocket_client.h) (dòng 11):
   ```c
   // Điền địa chỉ IP máy tính đang chạy Python server (xem bằng lệnh ipconfig)
   #define WS_SERVER_URI "ws://192.168.88.64:8765"
   ```

### Bước 3: Biên dịch Firmware (Build)
Mở terminal ESP-IDF (hoặc ESP-IDF PowerShell):
```powershell
# Chuyển vào thư mục dự án
cd smart-speaker-esp32

# Thiết lập target chip là ESP32-S3 (nếu biên dịch lần đầu)
idf.py set-target esp32s3

# Tiến hành biên dịch toàn bộ dự án
idf.py build
```
Khi build xong, màn hình sẽ thông báo: `Project build complete. To flash, run: idf.py flash`.

### Bước 4: Nạp Firmware và Xem Log Serial
Cắm kit ESP32-S3 vào cổng USB máy tính. Kiểm tra cổng COM (ví dụ `COM10`):
```powershell
idf.py -p COM10 flash monitor
```
*(Để thoát khỏi Serial Monitor bất cứ lúc nào, nhấn tổ hợp phím `Ctrl + ]`)*.

---

## 5. Hướng dẫn Tùy biến (Customization Guide)

### 1. Thay đổi chân kết nối phần cứng (Pin Mapping)
Tất cả chân được định nghĩa duy nhất tại [main/board/board_pins.h](file:///c:/Users/zcaub/smart-speaker-esp32/main/board/board_pins.h). Nếu bạn dùng kit khác hoặc muốn đổi chân để tránh trùng với ngoại vi khác:
```c
#define BOARD_MIC_I2S_BCLK_GPIO     GPIO_NUM_4
#define BOARD_MIC_I2S_WS_GPIO       GPIO_NUM_5
#define BOARD_MIC_I2S_DATA_GPIO     GPIO_NUM_6

#define BOARD_SPK_I2S_BCLK_GPIO     GPIO_NUM_7
#define BOARD_SPK_I2S_WS_GPIO       GPIO_NUM_8
#define BOARD_SPK_I2S_DATA_GPIO     GPIO_NUM_9

#define BOARD_USER_BUTTON_GPIO      GPIO_NUM_0  // Nút BOOT
```

### 2. Điều chỉnh Âm lượng Loa (Volume Control)
Trong [main/audio/audio_output.c](file:///c:/Users/zcaub/smart-speaker-esp32/main/audio/audio_output.c):
- `audio_output_set_volume(85)`: Đặt âm lượng từ `0` đến `100%`. Mặc định 85% cho âm thanh to rõ và không méo tiếng.

### 3. Điều chỉnh Độ nhạy Micro (Gain & Noise Filter)
Trong [main/audio/audio_input.c](file:///c:/Users/zcaub/smart-speaker-esp32/main/audio/audio_input.c):
- `#define MIC_DIGITAL_GAIN_MULTIPLIER 5.0f`: Hệ số khuếch đại tín hiệu micro. Nếu nói ở khoảng cách xa (2-3 mét), có thể tăng lên `6.0f` – `7.0f`.
- Tích hợp sẵn bộ lọc thông cao **IIR High-Pass Filter 80Hz** và **Soft Limiter** chống rè tiếng khi nói quá to.

### 4. Cơ chế Đàm thoại Đa lượt (Multi-turn Features)
- **Barge-in (Cắt ngang khi AI đang nói)**: Khi loa đang phát câu trả lời, nếu bạn nhấn nút BOOT, hệ thống sẽ lập tức tắt loa ngay và mở mic cho bạn ra lệnh mới.
- **Manual Stop (Dừng thủ công)**: Nếu đang nói mà bạn bấm nút BOOT lần nữa, mic sẽ chốt câu hỏi ngay lập tức và gửi đi xử lý mà không cần đợi 1.3s im lặng.
- **Listen Beep (Âm ting)**: Khi mic sẵn sàng nghe, loa phát một âm ting thanh thoát (nốt C6 1046.5Hz, 80ms) thông báo cho người dùng.

---

## 6. Lưu ý Sống còn về Phần cứng & Kernel (Hardware Caveats)

1. **Về bộ nhớ PSRAM / SPIRAM**:
   - Kit ESP32-S3 có 8MB Octal PSRAM. Tuy nhiên, việc bật `CONFIG_SPIRAM=y` trong `sdkconfig` có thể dẫn đến hiện tượng **RTC Watchdog Reset Bootloop** (`rst:0x10`) do trình memtest kiểm tra 8MB RAM lúc khởi động quá lâu.
   - Do đó, firmware hiện tại được tối ưu hóa chạy hoàn toàn trên **Internal SRAM (SRAM nội bộ)** với RingBuffer 64KB truyền mạng cực nhanh (>150 KB/s), hoạt động ổn định 100% không bao giờ tràn bộ nhớ.
2. **Cấp nguồn cho Loa MAX98357A**:
   - Hãy nối chân `VIN` của MAX98357A vào nguồn **5V (VBUS USB)** thay vì 3.3V. Nguồn 5V giúp IC công suất phát ra âm thanh mạnh mẽ, không bị sụt áp làm reset chip ESP32 khi mở âm lượng tối đa.
3. **Lỗi `Access is denied` (COM port busy) khi nạp**:
   - Nếu chạy lệnh nạp bị báo lỗi quyền truy cập cổng COM, do terminal Serial Monitor cũ đang chiếm cổng. Hãy nhấn `Ctrl + ]` ở terminal cũ để giải phóng cổng COM trước khi nạp.

---

## 7. Khởi động AI Server
Vui lòng xem hướng dẫn chi tiết về cấu hình mô hình LLM, STT Whisper và Edge-TTS tại:  
👉 **[Hướng dẫn Máy chủ AI (server/README.md)](file:///c:/Users/zcaub/smart-speaker-esp32/server/README.md)**
