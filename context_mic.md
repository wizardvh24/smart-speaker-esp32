# Context: đường mic, định dạng và gửi dữ liệu mic

So sánh hai bản. Cập nhật: 16/12/2026.

- **Bản hiện tại (1 mic):** code trong thư mục làm việc, HEAD `1bc386f`.
- **Bản 2 mic:** nằm trong `git stash@{0}` ("wip: smart speaker changes 2 mic"). Lấy lại bằng `git stash apply`.

Xem thêm `context.md` cho bối cảnh chung của dự án.

---

## 1. Tóm tắt khác biệt

| | Bản hiện tại (1 mic) | Bản 2 mic (stash) |
|---|---|---|
| Số mic | 1 (L/R → GND, kênh trái) | 2: mic 1 L/R → GND (trái), mic 2 L/R → GPIO15 mức 1 (phải) |
| Chế độ I2S RX | Philips, **mono**, slot LEFT, dữ liệu **32 bit** | Philips, **stereo**, dữ liệu **16 bit** trong khe 32 bit |
| Lấy 16 bit cao | Phần mềm: `raw >> 16` | Phần cứng (left-align), đã kiểm trên chip |
| DMA | 16 desc × 320 khung = 320 ms, 20.480 B | 10 desc × 320 khung = 200 ms, 12.800 B |
| Pull-down GPIO6 | Không | Có, để mic không gắn đọc ra 0 |
| Phát hiện mic hỏng | Không | 1 khung hằng số → bỏ mic ngay; ổn định 5 s mới dùng lại |
| Lọc / gain / limiter | 1 bộ | Riêng từng mic (cùng tham số) |
| Wake word | 1 mic | Từng mic, một mic nghe thấy là đủ |
| Gửi lên server | PCM mono của mic 1 | PCM mono của **một** mic được chọn (không trộn) |
| Định dạng uplink | `pcm_s16le`, 16 kHz, 1 kênh, 32 KB/s | **Giống hệt** |
| Chờ tối đa khi gửi 1 frame | 3 s (cố định) | 8 s (Kconfig `VIKA_AUDIO_SEND_TIMEOUT_MS`) |
| Bộ đệm gửi TCP | 5.760 B | 11.520 B |
| Tiết kiệm điện WiFi | Bật (mặc định IDF) | Tắt (Kconfig `WIFI_DISABLE_POWER_SAVE`) |
| Mã WiFi trong RAM (`ESP_WIFI_IRAM_OPT`, `RX_IRAM_OPT`) | Bật | Tắt (lấy ~17 KB RAM cho mic 2) |
| CPU | 160 MHz | 240 MHz |
| Log chẩn đoán | `Streaming: N KB sent` | Thêm `[MICx]` mỗi 10 s, `[TCP]` khi gửi chậm hoặc lỗi |

Bản 2 mic có thêm `sdkconfig.1mic`: chạy code mới ở chế độ 1 mic nhưng giữ thiết lập cũ (mono 32 bit, 16 desc, 160 MHz, mã WiFi trong RAM, TCP 5.760 B, chờ gửi 3 s, giữ tiết kiệm điện). Dùng để so sánh lỗi mạng với bản cũ.
- Build 1 mic: `idf.py -B build_1mic -D SDKCONFIG=sdkconfig.1mic -p COM10 build flash monitor`
- Build 2 mic: `idf.py -p COM10 build flash monitor`

---

## 2. Phần cứng mic

| INMP441 | Mic 1 | Mic 2 (chỉ bản 2 mic) |
|---|---|---|
| VDD | 3V3 | 3V3 |
| GND | GND | GND |
| SCK/BCLK | GPIO4 | GPIO4 (chung) |
| WS/LRCL | GPIO5 | GPIO5 (chung) |
| SD | GPIO6 | GPIO6 (chung) |
| L/R | GND → kênh trái | GPIO15, firmware giữ mức 1 → kênh phải |

INMP441 phát 24 bit trong khe 32 bit và tự nhả chân SD ngoài khe của mình, nên hai mic nối chung một chân data được. Clock giống nhau ở cả hai bản: 16 kHz × 2 khe × 32 bit = BCLK 1,024 MHz.

---

## 3. Đường mic: bản hiện tại (1 mic)

```
INMP441 ──I2S RX (mono 32 bit, DMA 16×20 ms)──► audio_input_read()
   raw >> 16 → lọc thông cao 80 Hz → × gain → soft limiter → int16
        │
        ▼  disp_reader_task (ưu tiên 6), mỗi khung 20 ms = 320 mẫu = 640 B
   ├─► pre-roll vòng 15 khung (300 ms, 9,6 KB)
   ├─► khi đang có lượt thoại: xRingbufferSend(mic_ringbuf, 640 B, không chờ)
   │       (ring đầy → bỏ khung, log "Uplink RingBuffer full! Dropped")
   └─► khi rảnh, hoặc khi đang thu (bỏ 1 s đầu): xQueueSend(KWS queue, 640 B)
        │
        ▼  mic_send_task (ưu tiên 4), mỗi lượt thoại
   xRingbufferReceiveUpTo(≤ 2.560 B) → voice_backend_send_audio()
        │
        ▼  vika_backend: đóng gói frame → esp_websocket_client_send_bin(timeout 3 s)
```

### 3.1 audio_input (`main/audio/audio_input.c`)
- `I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(32BIT, MONO)`, `slot_mask = LEFT`, 16 kHz, cổng I2S tự chọn (I2S0 đã dành cho loa).
- `dma_desc_num = 16`, `dma_frame_num = 320` → 1.280 B/desc, tổng 20 KB, chịu được 320 ms không đọc.
- Khi start: đọc bỏ 6 khung (~120 ms) để tránh tiếng bụp lúc bật nguồn, rồi reset bộ lọc.
- Xử lý mỗi mẫu:
  1. `raw >> 16`
  2. HPF bậc 1 ~80 Hz: `y = 0.9695 · (y_prev + x − x_prev)`
  3. `× gain`: mặc định 6,5; hạ xuống `CONFIG_VOICE_BARGEIN_MIC_GAIN_X10/10` = 2,0 khi loa đang phát và không gửi uplink
  4. Soft limiter: ngưỡng 24.000, trần 32.000
- API: `audio_input_read(int16_t *dest, size_t samples, size_t *read, TickType_t wait)`.

### 3.2 audio_dispatcher (`main/audio/audio_dispatcher.c`)
- Một task đọc duy nhất (`disp_reader_task`, stack 4.096, ưu tiên 6), khung trên stack.
- Pre-roll 15 × 640 B. `audio_dispatcher_start_uplink(ring)` xả hết pre-roll vào ring rồi bật uplink.
- `set_uplink_muted(true)` khi đang phát câu đáp "Dạ"/"Có em": bỏ khung live, giữ pre-roll.
- KWS queue: 8 phần tử × 640 B (tạo ở `main.c`).

### 3.3 voice_session (`main/app/voice_session.c`)
- `mic_ringbuf` 32 KB (~1 s audio). Phải đủ chứa pre-roll và audio trong lúc chờ `session_ready` và chờ phiên cũ huỷ khi ngắt lời. Không giảm.
- `mic_send_task` (ưu tiên 4), mỗi lượt:
  1. Nếu backend còn bận, chờ phiên cũ kết thúc (`BARGEIN_CANCEL_WAIT_MS` = 800).
  2. `voice_backend_begin_turn(wake_score, 4800)` gửi `session_start`; pre-roll = 4.800 mẫu.
  3. Chờ `session_ready` tối đa 3 s. **Không được gửi PCM trước `session_ready`.**
  4. Lặp: `xRingbufferReceiveUpTo(≤ 2.560 B, chờ 20 ms)` → `voice_backend_send_audio()`. Gửi lỗi thì log `WebSocket send failed`, bỏ dữ liệu đó, chờ 10 ms rồi làm tiếp.
  5. Log `Streaming: N KB sent (x s audio), RMS` mỗi ~32.000 B.
  6. Kết thúc (server gửi `input_stop`, hết thời lượng, hoặc bấm nút) → `input_end`.

### 3.4 vika_backend: đóng gói và gửi (`main/network/vika_backend.c`, `vika_protocol.c`)
- `vika_pack_audio_frame()` ghi vào `s_tx_frame` (3.072 B, cấp phát lúc init):
  ```
  [4 byte độ dài JSON, big-endian][JSON header][PCM]
  JSON = {"v":1,"session_id":"…","stream_id":1,"seq":N,"sample_start":S,"sample_count":C}
  ```
  - PCM phải có số byte chẵn và tối đa 2.560 B.
  - `seq` bắt đầu từ 0 và tăng 1 mỗi frame. `sample_start` cộng dồn số mẫu mono đã gửi. Tối đa 265.600 mẫu (16,6 s) mỗi lượt.
- `esp_websocket_client_send_bin(..., timeout 3000 ms)`. Hết thời gian thì thư viện coi kết nối là treo, cắt kết nối, và lượt bị huỷ.
- WebSocket client: `buffer_size` = `CONFIG_VIKA_WS_BUFFER_SIZE` (4.096), `network_timeout_ms` 10.000, `reconnect_timeout_ms` 5.000, ping 20 s, stack task 6.144.
- `session_start` khai báo `input_format` và `output_format` là `{"encoding":"pcm_s16le","sample_rate":16000,"channels":1}`.

### 3.5 Yêu cầu của ServerVika (team server xác nhận)
- Chỉ nhận `pcm_s16le`, 16 kHz, **mono**, `stream_id` 1.
- Mỗi frame 1–1.280 mẫu (tối đa 80 ms = 2.560 B PCM, chưa tính header).
- Khai báo stereo bị trả `unsupported_format`; độ dài sai bị trả `invalid_audio_length`. Các lượt lỗi thực tế **không** có hai mã này.

---

## 4. Đường mic: bản 2 mic (stash)

```
2× INMP441 ──I2S RX (stereo 16 bit, DMA 10×20 ms)──► audio_input_read(dest[2][320])
   theo dõi mức thô từng mic (phát hiện mic hỏng / chập chờn)
   từng mic: HPF 80 Hz → × gain → soft limiter
        │
        ▼  disp_reader_task: s_frame[2][320] (static)
   chọn 1 mic gửi lên server: uplink_frame()
   ├─► pre-roll 15 khung (mono, của mic đang chọn)
   ├─► mic_ringbuf: 640 B mono của mic đang chọn   ← định dạng gửi đi KHÔNG đổi
   └─► KWS queue: 1.280 B (mic 1 + mic 2), 6 phần tử
        │
        ▼  kws_task: vika_v2_process_frame(mic1, mic2 hoặc NULL, res[2])
        │
        ▼  mic_send_task / vika_backend: như bản cũ
           (khác: chờ gửi 8 s, log [TCP], bộ đệm TCP 11.520 B, tắt tiết kiệm điện WiFi)
```

### 4.1 audio_input
- `I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(16BIT, STEREO)`, `slot_bit_width = 32BIT`, `ws_width = 32`, `slot_mask = BOTH`.
  - Phần cứng giữ 16 bit cao. Bộ đệm xen kẽ `[L0, R0, L1, R1, …]` = `s_raw[320][2]`.
  - Đã kiểm trên chip bằng cách nối WS vào data nội bộ: đọc ra `0000/ffff`, nghĩa là đúng 16 bit cao, trái trước phải sau.
- GPIO15 được đặt mức 1 **trước** khi khởi tạo I2S, để hai mic không cùng lái chân SD.
- Đọc luôn trọn 1.280 B = trọn một DMA desc, nên thứ tự trái/phải không thể lệch.
- `audio_input_mic_alive(m)`:
  - Mỗi khung 20 ms nào có đỉnh-đỉnh nhỏ hơn 2 (hằng số) → coi như mất mic ngay.
  - Cần 250 khung liên tục (5 s) có tín hiệu mới dùng lại.
  - Log `[MICx] OK / CHAP CHON / IM LANG / dang kiem tra` mỗi 10 s, kèm rms, đỉnh-đỉnh, dc và số lần mất tín hiệu.
- Ở chế độ 1 mic (`MIC2_ENABLE=n`): đọc mono 32 bit, 16 desc, `>> 16` như bản cũ, không pull-down.

### 4.2 Chọn mic gửi lên server
- `audio_dispatcher_set_uplink_mic(m)`. Mặc định mic 1. Lựa chọn được giữ cho tới lần wake sau.
- Khi wake: chọn mic 2 nếu điểm gần đây của mic 2 lớn hơn mic 1 quá 0,10; không thì mic 1.
- Nếu mic đang chọn không có tín hiệu mà mic kia có, tự dùng mic kia.
- Pre-roll lưu theo mic đang chọn. Nếu vừa đổi mic, đoạn pre-roll có thể là của mic trước.

### 4.3 Wake word hai mic (`components/vika_kws_v2`)
- Một model, một tensor arena (48 KB). Cấp thêm `s_spare_state` 20.944 B lúc khởi động.
- Sau mỗi `Invoke()` hoán đổi trạng thái: `input ← spare (mic kia)`, `spare ← output (mic vừa chạy)`. Cách này dùng được cả khi input và output chung vùng nhớ (state 3, 4, 5).
- Frontend dùng một FFT phức chung cho hai mic (mic 1 ở phần thực, mic 2 ở phần ảo); chỉ `history` là riêng từng mic.
- Mic 2 không có tín hiệu, hoặc KWS queue dồn từ 4 phần tử trở lên (CPU không kịp) → chỉ chạy mic 1 trong 5 s, và trạng thái mic 2 làm lại từ đầu.
- Mic 1 không có tín hiệu → điểm của mic 1 không được đánh thức loa.
- Chỉ bật mic 2 nếu SRAM trống ≥ 20,9 KB + 8 KB stack + `MIC2_WAKE_MIN_FREE_KB` (130 KB).
- Ngắt lời: mỗi mic ước lượng hệ số tiếng vọng của loa riêng.

### 4.4 Gửi dữ liệu
- Định dạng, đóng gói, `seq` và `sample_start` **không đổi** so với bản cũ.
- Khác ở mức mạng:
  - Chờ gửi 8 s thay vì 3 s, để TCP kịp gửi lại sau một lần mất gói (1,5 s rồi 3 s).
  - `LWIP_TCP_SND_BUF_DEFAULT` 11.520: có nhiều gói đang bay hơn, nên mất gói được phát hiện nhanh hơn.
  - `esp_wifi_set_ps(WIFI_PS_NONE)` sau khi có IP.
  - Log `[TCP]` (đọc `tcp_active_pcbs` qua `tcpip_try_callback`): in `cua_so_server`, `cwnd`, `cho_ack`, `chua_gui`, `gui_lai`, `rto`, `persist` và lần gửi chậm nhất khi lần gửi chậm hơn 300 ms, cùng mỗi lần lỗi.

---

## 5. Lỗi đang điều tra: uplink nghẽn rồi mất kết nối

Hiện tượng (thấy trên bản 2 mic): `Uplink RingBuffer full! Dropped …`, sau đó `transport_poll_write(0)`, `Mat ket noi giua luot - huy luot`.

Số đo lúc lỗi:
```
cua_so_server=65535  cwnd=1440  cho_ack=1  chua_gui=5  gui_lai=2  rto=6000ms  persist=0
```
- Server vẫn còn trống 64 KB để nhận và `persist` = 0, nên server đọc bình thường.
- `gui_lai` > 0 và `rto` tăng dần → gói từ loa lên bị mất trên đường truyền.
- Ping từ máy tính: tới loa trung bình 50–115 ms (có lúc 657 ms), gói 1.400 B mất 2%; tới router 3 ms; tới server 9–12 ms.

Nghi vấn:
1. Thay đổi của bản 2 mic: tắt mã WiFi trong RAM (bộ nhớ đệm lệnh chỉ 16 KB, mã WiFi tranh chỗ với model wake word đọc từ flash) và CPU 240 MHz.
2. Mạng hoặc router trên đường 192.168.88.x → 10.2.x.

Cách tách: so bản cũ (HEAD, hoặc `sdkconfig.1mic`) với bản 2 mic.
- Bản cũ cũng lỗi → nghiêng về mạng/server; nhờ team server `tcpdump` cổng 8765 trong một lượt lỗi.
- Chỉ bản 2 mic lỗi → bật lại `ESP_WIFI_IRAM_OPT` và `ESP_WIFI_RX_IRAM_OPT` (bù RAM bằng cách tắt `MIC2_WAKE_ENABLE`), hoặc quay về 160 MHz, rồi thử từng thay đổi một.

---

## 6. Tệp liên quan

| Tệp | Vai trò |
|---|---|
| `main/board/board_pins.h` | Chân mic. Bản 2 mic thêm `BOARD_MIC2_LR_GPIO` = GPIO15 |
| `main/audio/audio_input.c/.h` | I2S RX, lọc, gain, phát hiện mic hỏng (bản 2 mic) |
| `main/audio/audio_dispatcher.c/.h` | Pre-roll, uplink ring, KWS queue, chọn mic gửi lên |
| `main/app/voice_session.c` | `mic_ringbuf` 32 KB, `mic_send_task` |
| `main/network/vika_backend.c` | `session_start`, gửi frame audio, `input_end`, log `[TCP]` |
| `main/network/vika_protocol.c/.h` | Đóng gói frame, giới hạn kích thước |
| `main/network/wifi_manager.c` | Tắt tiết kiệm điện WiFi (bản 2 mic) |
| `main/main.c` | `kws_task`, cổng ngắt lời, chọn mic khi wake |
| `components/vika_kws_v2/` | Model và frontend, hoán đổi trạng thái 2 mic |
| `main/Kconfig.projbuild` | Bản 2 mic: `MIC2_ENABLE`, `MIC2_WAKE_ENABLE`, `MIC2_WAKE_MIN_FREE_KB`, `VIKA_AUDIO_SEND_TIMEOUT_MS`, `WIFI_DISABLE_POWER_SAVE` |
| `sdkconfig`, `sdkconfig.1mic` | Cấu hình 2 mic và cấu hình 1 mic kiểu cũ (nằm trong stash) |




I (98690) DISPATCHER: Uplink live frames UNMUTED
I (98690) VOICE: -> Mic mở, đang nghe câu hỏi...
W (99660) DISPATCHER: Uplink RingBuffer full! Dropped (1 total)
I (99710) MAIN: [KWS] het pha ranh: max_score=0.637 max_rms=0.5152
I (100500) MAIN: [KWS] frame=4900 vad=1 rms=0.16420 score=0.0000 max_score=0.6367 hits=0 cd=0 nn=6.22ms
W (100660) DISPATCHER: Uplink RingBuffer full! Dropped (51 total)
E (101220) transport_ws: Error transport_poll_write(0)
E (101220) websocket_client: esp_transport_write() returned 0, transport_error=ESP_OK, tls_error_code=0, tls_flags=0, errno=0
E (101220) vika_be: Gateway tu choi: 503 - server het cho ket noi, chua ready, hoac device 'vieonspeaker6677' dang co mot ket noi khac mo. Loi PHIA SERVER: xem /healthz va muc Thiet bi tren dashboard.
I (101240) websocket_client: Reconnect after 5000 ms
W (101240) vika_be: Mat ket noi gateway
W (101250) vika_be: Mat ket noi giua luot - huy luot
I (101250) vika_be: SRAM thap nhat trong luot: 21 KB
W (101260) VOICE: WebSocket send failed for 1920 bytes
W (101270) VOICE: WebSocket send failed for 2560 bytes
W (101280) VOICE: WebSocket send failed for 2560 bytes
W (101290) VOICE: WebSocket send failed for 2560 bytes
W (101300) VOICE: WebSocket send failed for 2560 bytes
W (101310) VOICE: WebSocket send failed for 2560 bytes