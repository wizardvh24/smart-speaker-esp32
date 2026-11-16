# Kế hoạch Triển khai Nhúng trên ESP32-S3 (Embedded Deployment Plan)

Tài liệu này xác định giao diện lập trình C/C++, phân bổ tài nguyên phần cứng (RAM/Flash/CPU Core), cơ chế xử lý đa nhiệm FreeRTOS và kế hoạch tích hợp không rủi ro vào firmware Loa thông minh hiện tại.

---

## 1. Giao diện Module C/C++ Độc lập (`vika_kws.h`)

Để đảm bảo nguyên tắc phân tách trách nhiệm (Decoupled Architecture), module nhận diện từ khóa được đóng gói hoàn toàn đằng sau một giao diện C sạch sẽ, độc lập với phần còn lại của firmware:

```c
#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    VIKA_KWS_NO_DETECTION = 0,   /**< Không phát hiện từ khóa ViKa */
    VIKA_KWS_DETECTED     = 1,   /**< Đã phát hiện từ khóa ViKa thành công! */
    VIKA_KWS_ERROR        = -1   /**< Lỗi xử lý âm thanh hoặc suy luận mô hình */
} vika_kws_result_t;

/**
 * @brief Khởi tạo runtime TFLite Micro, cấp phát Tensor Arena và nạp mô hình INT8.
 * 
 * @return esp_err_t ESP_OK nếu khởi tạo thành công, ESP_ERR_NO_MEM nếu thiếu RAM.
 */
esp_err_t vika_kws_init(void);

/**
 * @brief Đưa một khung âm thanh PCM 16-bit Mono vào cửa sổ trượt và thực hiện suy luận.
 * 
 * @param pcm16 Con trỏ mảng mẫu âm thanh PCM 16kHz Signed 16-bit.
 * @param sample_count Số lượng mẫu trong khung (thường là 320 mẫu = 20ms).
 * @param out_score Con trỏ nhận điểm số xác suất (0.0f đến 1.0f), có thể truyền NULL.
 * @return vika_kws_result_t Kết quả phát hiện.
 */
vika_kws_result_t vika_kws_process_audio(const int16_t *pcm16, size_t sample_count, float *out_score);

/**
 * @brief Xóa sạch bộ đệm cửa sổ trượt và reset trạng thái phát hiện về ban đầu.
 */
void vika_kws_reset(void);

/**
 * @brief Hủy cấp phát tài nguyên và giải phóng bộ nhớ của mô hình.
 */
void vika_kws_deinit(void);

#ifdef __cplusplus
}
#endif
```

---

## 2. Ngân sách Bộ nhớ (Memory Budget) trên ESP32-S3

Thiết bị đang hoạt động trên **Pure Internal SRAM** (không kích hoạt PSRAM). Tổng SRAM khả dụng cho ứng dụng khoảng ~300 KB.

### 1. Phân bổ Bộ nhớ RAM (SRAM Budget):

| Thành phần | Lượng RAM cấp phát | Mục đích sử dụng |
| :--- | :--- | :--- |
| **TFLM Tensor Arena** | **$36\text{ KB}$** | Cấp phát bộ nhớ kích hoạt (Activations) cho mô hình DS-CNN |
| **KWS Sliding Buffer** | **$32\text{ KB}$** | Lưu 16,000 mẫu âm thanh PCM 16-bit (1.0 giây audio) |
| **Pre-roll RingBuffer**| **$12.8\text{ KB}$**| Lưu 6,400 mẫu âm thanh PCM 16-bit (400ms pre-roll) |
| **MFCC Feature Buffer**| **$4\text{ KB}$** | Lưu ma trận đặc trưng $49 \times 40$ kiểu số nguyên `int8` |
| **Stack cho KWS Task** | **$6\text{ KB}$** | Bộ nhớ ngăn xếp cho FreeRTOS task chạy inference |
| **TỔNG CỘNG CHO KWS** | **$\approx 90.8\text{ KB}$** | **Hoàn toàn nằm trong giới hạn an toàn của Internal SRAM** |

### 2. Phân bổ Bộ nhớ Flash (Flash Partition Budget):

- Hiện trạng: Phân vùng `factory` app là **$1,048,576\text{ bytes}$** ($1\text{ MB}$). Firmware hiện tại chiếm **$923,888\text{ bytes}$** ($902\text{ KB}$).
- Dung lượng Flash còn trống: **$124\text{ KB}$**.
- Mô hình `model.tflite` (INT8): **$\approx 35\text{ KB}$**.
- Thư viện runtime TFLM: **$\approx 55\text{ KB}$**.
- *Giải pháp an toàn*:
  - Ban đầu tối ưu model để nằm vừa vặn trong $124\text{ KB}$ còn lại.
  - Khi cần thiết, kit ESP32-S3 có tới **$16\text{ MB}$ Flash vật lý**; chỉ cần chuyển cờ cấu hình `CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y` và phân vùng `partitions_two_ota.csv` là mở rộng dung lượng ứng dụng lên $2\text{ MB} - 4\text{ MB}$ thoải mái.

---

## 3. Lập lịch Đa nhiệm FreeRTOS (Task Scheduling)

ESP32-S3 có 2 nhân CPU (Core 0 và Core 1). Để đảm bảo không bao giờ bị nghẽn luồng âm thanh hay mất gói mạng, các task được phân bổ như sau:

```text
 ┌───────────────────────────────────────┬───────────────────────────────────────┐
 │                CORE 0                 │                CORE 1                 │
 ├───────────────────────────────────────┼───────────────────────────────────────┤
 │ • Wi-Fi Driver & TCP/IP Stack         │ • mic_capture_task (Priority 6)       │
 │ • esp_websocket_client Task           │   Đọc I2S RX DMA, đẩy vào 2 buffer   │
 │ • audio_output_task (MAX98357A I2S TX)│ • vika_kws_task (Priority 4)          │
 │                                       │   Chạy MFCC + TFLM Inference (15ms)   │
 │                                       │   cứ mỗi chu kỳ 100ms                 │
 └───────────────────────────────────────┴───────────────────────────────────────┘
```

- **Mức tải CPU dự kiến cho KWS**: Chạy 1 lần inference mất khoảng $15\text{ ms}$ trên Core 1. Cứ $100\text{ ms}$ chạy 1 lần $\rightarrow$ Mức chiếm dụng CPU Core 1 chỉ khoảng **$15\%$**, Core 1 vẫn còn rảnh $85\%$ thời gian!

---

## 4. Kịch bản Đánh thức & Phòng ngừa Lỗi (Fallback & Safety)

1. **Nút bấm BOOT (GPIO 0) làm phương án dự phòng vĩnh viễn**:
   - Nếu mô hình KWS bị tắt, chưa khởi tạo được, hoặc trong môi trường quá ồn không gọi được tên: Người dùng bấm nút BOOT vẫn mở mic đàm thoại bình thường.
2. **Cờ cấu hình bật/tắt linh hoạt**:
   - Trong firmware có cờ định nghĩa `#define CONFIG_ENABLE_VIKA_KWS 1`. Khi đặt bằng `0`, firmware tự động bỏ qua toàn bộ module KWS và hoạt động ở chế độ Push-to-Talk thuần túy.
3. **Chống kích hoạt lặp (Re-trigger Cooldown)**:
   - Khi phát hiện "ViKa", task KWS lập tức tạm dừng (Suspend). Loa phát âm ting chào và mở phiên thu âm câu hỏi.
   - Chỉ khi nào toàn bộ câu trả lời của AI kết thúc và hệ thống quay về trạng thái `IDLE`, task KWS mới được kích hoạt trở lại để tiếp tục nghe từ khóa mới.
