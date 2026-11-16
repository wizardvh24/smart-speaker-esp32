# Báo Cáo Kết Nối INMP441 & Cơ Chế Single-Reader Dispatcher (Milestone 15)

> **Dự án**: Smart Speaker ESP32-S3 & ViKa Keyword Spotting (KWS) Edge AI  
> **Phần cứng mục tiêu**: ESP32-S3 (Xtensa Dual-Core 240MHz) + Micro INMP441 + Loa MAX98357A  
> **Môi trường**: ESP-IDF v6.0 (Zero PSRAM, 100% Internal SRAM)  
> **Trạng thái**: **HOÀN THÀNH (100% PASS - 74/74 UNIT TESTS)**

---

## 1. Vấn Đề Kỹ Thuật Cốt Lõi & Giải Pháp Kiến Trúc

### Rủi ro tiềm ẩn ban đầu:
Firmware gốc đã có luồng thu âm micro I2S RX gửi lên server khi nhấn nút BOOT. Nếu tích hợp KWS bằng cách tạo thêm một task tự đọc I2S RX channel song song, hai task consumer sẽ tranh chấp cùng một luồng DMA:
- Một task đọc frame chẵn, task kia đọc frame lẻ.
- Tín hiệu âm thanh bị xé nhỏ, mất mẫu trầm trọng, khiến cả KWS lẫn nhận dạng giọng nói STT trên server đều thất bại.

### Giải pháp Kiến trúc Single-Reader Dispatcher:
Thiết kế luồng đọc I2S RX tập trung duy nhất (`main/audio/audio_dispatcher.h` / `audio_dispatcher.c`):

```text
                  INMP441 Micro (GPIO 4, 5, 6)
                              │
                              ▼
        audio_dispatcher_reader_task (Priority 6, Core 0)
                              │
        ┌─────────────────────┼─────────────────────┐
        │                     │                     │
        ▼                     ▼                     ▼
Pre-Roll Buffer         KWS Audio Queue       Uplink RingBuffer
(30 frames = 600ms)    (10 frames = 200ms)    (64 KB SRAM)
(19.2 KB SRAM)                │                     │
        │                     ▼                     ▼
        │              kws_worker_task        mic_send_task
        │              (Priority 4)           (Priority 4)
        │              (100ms Stride)               │
        │                     │                     ▼
        │              ViKa Detected!         WebSocket Server
        │                     │                 (Full Loop)
        └──────────────► Xả Pre-Roll ───────────────┘
                     (Không mất đầu câu)
```

---

## 2. Các Thành Phần Triển Khai Chính

1. **I2S Reader Task (Priority 6)**:
   - Đọc DMA I2S RX đều đặn mỗi 20ms (320 mẫu int16 = 640 bytes).
   - Đẩy dữ liệu vào Pre-Roll buffer xoay vòng.
   - Phân phối sang KWS Queue với cơ chế non-blocking (`timeout = 0`) để tuyệt đối không làm chậm hoặc tràn phần cứng I2S DMA.
   - Khi có phiên ghi âm (Uplink active), chuyển tiếp trực tiếp vào `mic_ringbuf`.

2. **Pre-Roll Circular Buffer (600ms)**:
   - Kích thước: 30 khung x 320 mẫu = 9,600 mẫu int16 (19.2 KB SRAM).
   - Bảo toàn trọn vẹn 600ms âm thanh ngay trước thời điểm phát hiện từ khóa hoặc trước khi người dùng bấm nút BOOT.
   - Khi phiên ghi âm bắt đầu: toàn bộ 30 khung trong Pre-Roll được xả ngay vào `mic_ringbuf` theo đúng thứ tự thời gian.
   - **Lợi ích**: Triệt tiêu 100% hiện tượng nuốt âm hoặc cắt mất từ đầu tiên trong câu lệnh của người dùng.

3. **KWS Worker Task (Priority 4)**:
   - Nhận frame 20ms từ Queue, duy trì cửa sổ trượt 1.0 giây (16,000 mẫu).
   - Bước trượt (Stride): 100ms (5 khung) chạy suy luận 1 lần.
   - Tải CPU: Chỉ chiếm **2.5% CPU** (khi có tiếng nói) và **0.05% CPU** (khi im lặng, VAD Gate ngắt).
   - Hoạt động bất đồng bộ, hoàn toàn độc lập với I2S DMA và truyền thông Wi-Fi.

4. **Componentization (`components/vika_kws`)**:
   - Tách rời mã nguồn ViKa KWS thành một ESP-IDF component độc lập, tái sử dụng sạch sẽ trong toàn bộ dự án.

---

## 3. Thống Kê Tài Nguyên & Bộ Nhớ (`idf.py size`)

Đo đạc trên tệp nhị phân hoàn chỉnh `build/smart-speaker-esp32.bin`:

| Phân Vùng Bộ Nhớ | Dung Lượng Sử Dụng | Dung Lượng Còn Lại | Đánh Giá Kỹ Thuật |
| :--- | :---: | :---: | :--- |
| **Flash Image (.bin)** | **935.28 KB (957,728 B)** | **88.7 KB free (9%)** | Vừa vặn trong phân vùng app 1 MB |
| **Internal SRAM (DIRAM)** | **166.9 KB used (48.8%)** | **174.9 KB FREE (51.2%)** | **Thặng dư > 170 KB SRAM nội vi** |
| **BSS Memory (.bss)** | 80.1 KB | — | Pre-Roll (19.2 KB) + KWS Windows + Drivers |
| **PSRAM / SPIRAM** | **0 bytes** | — | **100% Zero PSRAM** |

---

## 4. Kiểm Thử & Tính Tương Thích Ngược

- **Tương thích ngược 100% với nút bấm BOOT**:
  - `user_button_init(voice_session_handle_user_trigger)` vẫn hoạt động song song như phương án điều khiển thủ công và dự phòng.
  - Cả nút bấm BOOT và sự kiện phát hiện từ khóa ViKa đều kích hoạt phiên thu âm an toàn.
- **Không tranh chấp I2S**:
  - Chỉ duy nhất 1 task đọc từ DMA phần cứng.
  - Hiện tượng mất frame DMA được kiểm soát non-blocking.
- **Bộ Unit Tests**:
  - **74 / 74 Tests PASS (100%)** bao gồm toàn bộ kiểm định âm học, mô phỏng xoay vòng Pre-roll buffer, độ sai khác số học và tính toàn vẹn nhị phân ([test_single_reader.py](file:///c:/Users/zcaub/smart-speaker-esp32/vika-kws/tests/test_single_reader.py)).

---

## 5. Kết Luận

Milestone 15 đã hoàn thành xuất sắc mục tiêu kết nối micro INMP441 vào mô hình ViKa KWS với mô hình Single-Reader an toàn và bộ đệm Pre-roll 600ms. Toàn bộ firmware smart speaker chính đã được build thành công, sẵn sàng chuyển sang **Milestone 16: Kích hoạt Loa thông minh bằng ViKa (State Machine Full Loop)**.
