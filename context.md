# Context: Smart Speaker ESP32-S3 (VIKA)

Tóm tắt trạng thái dự án để tiếp tục làm việc (cho người hoặc trợ lý AI mới vào).
Cập nhật: 16/12/2026.

## 1. Dự án là gì

Loa thông minh tiếng Việt chạy trên ESP32-S3:

- Wake word **"Vika ơi"** chạy ngay trên chip (TFLite Micro).
- Hội thoại qua server **ServerVika**: loa gửi audio lên, server làm STT → LLM → TTS rồi gửi tiếng trả lời về.
- Ngắt lời (barge-in) bằng wake word, kể cả khi loa đang nói.
- Điều khiển thiết bị nhà thông minh qua home gateway (MQTT).
- Lập lịch: nhắc việc và điều khiển thiết bị theo giờ, theo hợp đồng server `schedule-recurrence-1`.

## 2. Phần cứng

- **ESP32-S3 N16R8.** PSRAM dùng không được (treo), nên mọi thứ chạy trên SRAM nội khoảng 512 KB.
- Toolchain **ESP-IDF 6.0** trên Windows (PowerShell). Cổng nạp **COM10** (CH343); COM4 và COM9 là Bluetooth, không nạp vào đó.

| Thiết bị | Chân |
|---|---|
| Mic INMP441 #1 | SCK GPIO4, WS GPIO5, SD GPIO6, L/R → GND (kênh trái) |
| Mic INMP441 #2 (bản 2 mic) | SCK/WS/SD nối chung với mic 1, L/R → **GPIO15** (firmware giữ mức 1 = kênh phải) |
| Loa MAX98357A | BCLK GPIO7, LRC GPIO8, DIN GPIO9, VIN 5 V |
| Cảm ứng chạm (module 3 chân, kiểu TTP223) | I/O GPIO10, chạm = mức 1 |
| Nút Vol+ / Vol− | GPIO1 / GPIO2, nối lên **3V3** (pull-down nội) |
| Nút BOOT | GPIO0, bấm = mức 0 |

Chi tiết đấu dây nằm trong `document/hardware_architechture_diagram.md`. Thư mục `document/` không được git theo dõi.

## 3. Cấu trúc code

| Thư mục | Nội dung |
|---|---|
| `main/main.c` | Khởi động; `kws_task` (wake word, cổng chống tự kích khi loa đang phát, ducking) |
| `main/audio/` | `audio_input` (I2S RX, lọc 80 Hz, gain, soft limiter), `audio_dispatcher` (1 task đọc mic → pre-roll 300 ms, uplink, KWS queue), `audio_output`, câu đáp ("Dạ", "Có em") |
| `main/app/voice_session.c` | Điều phối một lượt thoại; ring buffer mic 32 KB (đừng giảm) |
| `main/network/` | `vika_backend` (kênh `/v1/voice`), `vika_protocol`, `wifi_manager`, `vika_credentials.h` (**gitignore, chứa token, không bao giờ in ra hay commit**) |
| `main/control/` | Kênh `/v1/control`, danh mục thiết bị, cầu nối MQTT tới gateway |
| `main/sched/` | Lập lịch: `scheduler.c`, `sched_rule.c` (tính lần chạy kế, 21 selftest), `sched_canon.c` (JSON chuẩn hoá + SHA-256) |
| `components/vika_kws_v2/` | Model wake word streaming (6 state tensor), frontend log-mel 40 bin |
| `tools/control_mock` | Mock server cho kênh control. Vẫn theo giao thức lập lịch cũ v0.2. |

## 4. Giao thức audio với ServerVika

- Uplink: `pcm_s16le`, 16 kHz, **mono**, mỗi frame tối đa 2.560 byte PCM (80 ms). Đóng gói 4 byte độ dài JSON (big-endian) + JSON header + PCM; `seq` bắt đầu từ 0, `sample_start` tăng theo số mẫu mono.
- Server không nhận stereo. Với 2 mic, firmware **chọn một mic** để gửi chứ không trộn.

## 5. Trạng thái nhánh và code

- Nhánh `SPEAKER_DEVELOP_VIKASV`, HEAD `1bc386f` ("add function schedule").
- **Thư mục làm việc hiện là bản cũ 1 mic.** Toàn bộ thay đổi 2 mic nằm trong `stash@{0}` ("wip: smart speaker changes 2 mic"), gồm cả file chưa theo dõi `sdkconfig.1mic`.
  - Lấy lại: `git stash pop` (hoặc `git stash apply` để giữ bản trong stash).
- Chưa commit gì từ phiên 2 mic.

### Nội dung trong stash (bản 2 mic)

- **Đọc mic:** I2S stereo 16 bit trong khe 32 bit (đã kiểm trên chip: lấy đúng 16 bit cao, trái trước phải sau). DMA 10 desc (200 ms). GPIO6 pull-down để nhận ra mic không gắn.
- **Phát hiện mic hỏng:** chỉ cần 1 khung 20 ms toàn hằng số là bỏ mic đó ngay; phải ổn định liên tục 5 s mới dùng lại. Cách này chặn được lỗi dây lỏng làm wake word tự kích.
- **Wake word trên từng mic:** dùng chung 1 interpreter, hoán đổi 20.944 byte trạng thái mạng giữa 2 mic. Hai mic dùng chung một FFT phức. Đã kiểm trên chip: điểm chạy đồng thời 2 mic giống hệt chạy riêng (lệch 0). Tải khoảng 11/20 ms mỗi khung ở 240 MHz. Thiếu SRAM hoặc CPU không kịp thì tự quay về 1 mic.
- **Chọn mic gửi lên server:** mặc định mic 1; dùng mic 2 khi mic 2 chấm wake cao hơn hẳn (chênh hơn 0,10).
- **Cấu hình (`sdkconfig`):** CPU 240 MHz; tắt `ESP_WIFI_IRAM_OPT` và `ESP_WIFI_RX_IRAM_OPT` (lấy khoảng 17 KB RAM); `LWIP_TCP_SND_BUF_DEFAULT` 11520; tắt tiết kiệm điện WiFi; chờ tối đa 8 s khi gửi audio.
- **`sdkconfig.1mic`:** cấu hình cũ (160 MHz, mã WiFi trong RAM, bộ đệm TCP 5760, chờ gửi 3 s, giữ tiết kiệm điện) + `MIC2_ENABLE=n`, đọc mic mono 32 bit như cũ.
  - Build: `idf.py -B build_1mic -D SDKCONFIG=sdkconfig.1mic -p COM10 build flash monitor`
  - Bản 2 mic: `idf.py -p COM10 build flash monitor`
- **Log chẩn đoán `[TCP]`** trong `vika_backend.c`: in trạng thái TCP khi gửi bị chậm và lúc lỗi.
- **Sửa log 503 báo nhầm:** thư viện giữ mã HTTP của lần handshake trước, nên chỉ tin mã này khi lỗi xảy ra lúc đang kết nối. Sửa ở cả `vika_backend.c` và `control_channel.c`. Bản sửa cuối cùng **chưa được build**.

### Số đo trên board (bản 2 mic)

| | Bản cũ | Bản 2 mic |
|---|---|---|
| SRAM trống sau khi chạy đủ các phần | 39 KB | 41 KB |
| SRAM thấp nhất trong lượt thoại | 21–26 KB | 16–26 KB (mức sàn mong muốn ≥ 16 KB) |
| Tải KWS mỗi khung 20 ms | 8–12 ms (160 MHz) | ~11 ms (2 mic, 240 MHz) |

## 6. Vấn đề đang mở

1. **Uplink thoại bị nghẽn rồi mất kết nối giữa lượt (ưu tiên cao).** Log có `Uplink RingBuffer full`, sau đó `transport_poll_write(0)` và lượt bị huỷ.
   - Log TCP lúc lỗi: `cua_so_server=65535 gui_lai=2 cwnd=1440 rto=6000ms persist=0`. Server vẫn đọc bình thường; gói từ loa lên bị mất và phải gửi lại.
   - Ping tới loa trung bình 50–115 ms (có lúc 657 ms) và gói 1400 byte mất 2%. Tới router chỉ 3 ms, tới server 9–12 ms. Sóng WiFi rất khoẻ (−25 dBm).
   - Nghi vấn: (a) việc tắt mã WiFi trong RAM cộng CPU 240 MHz của bản 2 mic; (b) mạng hoặc router trên đường 192.168.88.x → 10.2.x.
   - **Đang làm:** người dùng build bản cũ để so sánh. Nếu bản cũ cũng lỗi thì nghiêng về mạng/server; nhờ team server `tcpdump` cổng 8765 trong một lượt lỗi. Nếu chỉ bản 2 mic lỗi thì tách từng thay đổi (bật lại WiFi IRAM, 160 MHz).
2. **Build `build_1mic` bị GCC crash** (internal compiler error trong `esp_lcd_panel_rgb.c`, file của IDF). Có vẻ ngẫu nhiên: chạy lại, hoặc đặt `CMAKE_BUILD_PARALLEL_LEVEL=4`.
3. **Server trả 503 thật khi loa vừa reset**, và `/v1/control` trả `control_connection_busy`. Có vẻ server chưa đóng kết nối cũ của thiết bị; loa tự thử lại sau 5 s. Nên báo team server.
4. **Mic 1 từng chập chờn** (dây lỏng): xen kẽ giá trị 0 và nhiễu gần kịch thang, làm wake word tự kích. Cần kiểm tra lại dây VDD, GND, SD.
5. **Cảm ứng chạm thỉnh thoảng báo chạm liên tục.** Module chỉ ra mức 0/1, nên độ nhạy chỉnh bằng tụ trên module (0–50 pF, tụ càng lớn càng kém nhạy). Đã đề xuất nhưng chưa làm: tăng thời gian giữ lên khoảng 120 ms, chống lặp, bỏ qua khi tín hiệu kẹt.

## 7. Việc khác còn treo

- Chờ log `schedule_receipt` từ người dùng.
- Đo lại tỉ lệ ngắt lời (barge-in) thành công.
- Chưa làm: tối ưu RAM cho lập lịch; cập nhật mock lên giao thức lập lịch mới; sửa comment sai trong `board_pins.h` (Vol+/− nối 3V3, không phải GND) ở bản cũ.

## 8. Quy ước làm việc

- Trả lời người dùng bằng tiếng Việt.
- Không in hay commit token và credential. `sdkconfig` được git theo dõi nên không đưa credential vào đó.
- Chỉ commit hoặc push khi người dùng yêu cầu.
- Đánh giá kỹ trước khi đổi bộ nhớ; tính năng mới không được làm hỏng tính năng thoại đang chạy.
- Đối xử các gateway như nhau.
- Người dùng thường tự build và nạp. Chỉ nạp khi COM10 trống, và không đóng monitor của người dùng.
- Trên Windows: build bằng PowerShell sau khi chạy `C:\Espressif\tools\Microsoft.v6.0.PowerShell_profile.ps1`, vì từ Git Bash idf.py báo lỗi MSys. Python dùng `C:\Espressif\tools\python\v6.0\venv\Scripts\python.exe`.
