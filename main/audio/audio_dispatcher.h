#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/ringbuf.h"
#include "freertos/queue.h"
#include "audio_input.h"

#ifdef __cplusplus
extern "C" {
#endif

// Số khung âm thanh lưu trong Pre-roll buffer (15 frames x 20ms = 300ms audio, 9.6 KB SRAM)
#define AUDIO_DISPATCHER_PREROLL_FRAMES    15
#define AUDIO_DISPATCHER_FRAME_SAMPLES     320  // 20ms @ 16kHz
#define AUDIO_DISPATCHER_FRAME_BYTES       (AUDIO_DISPATCHER_FRAME_SAMPLES * sizeof(int16_t)) // 640 bytes
// Một phần tử KWS queue: khung của mic 1, rồi tới khung của mic 2 (nếu có)
#define AUDIO_DISPATCHER_KWS_ITEM_BYTES    (AUDIO_DISPATCHER_FRAME_BYTES * AUDIO_INPUT_CHANNELS)

typedef struct {
    uint32_t total_frames_captured;     // Tổng số khung đã đọc từ I2S RX
    uint32_t uplink_frames_sent;        // Số khung đã chuyển tiếp lên luồng server
    uint32_t uplink_dropped_frames;     // Số khung uplink bị drop do RingBuffer đầy
    uint32_t uplink_muted_frames;       // Số khung live bỏ qua khi uplink đang tắt tạm (phát câu đáp)
} audio_dispatcher_stats_t;

/**
 * @brief Khởi tạo luồng Single-Reader Audio Dispatcher:
 *        - Khởi tạo phần cứng INMP441 I2S RX.
 *        - Cấp phát Pre-roll circular buffer (300ms = 9.6 KB SRAM).
 *        - Tạo I2S Reader Task (Priority 6).
 * 
 * @return esp_err_t ESP_OK nếu thành công.
 */
esp_err_t audio_dispatcher_init(void);

/**
 * @brief Kích hoạt luồng chuyển tiếp audio lên Server (Uplink):
 *        - Ngay lập tức xả toàn bộ Pre-roll buffer vào target_ringbuf.
 *        - Liên tục chuyển tiếp các frame 20ms tiếp theo từ mic vào target_ringbuf.
 * 
 * @param target_ringbuf Handle RingBuffer đích (ví dụ mic_ringbuf của voice_session).
 * @return esp_err_t ESP_OK nếu kích hoạt thành công.
 */
esp_err_t audio_dispatcher_start_uplink(RingbufHandle_t target_ringbuf);

/**
 * @brief Dừng luồng chuyển tiếp audio lên Server.
 * 
 * @return esp_err_t ESP_OK nếu thành công.
 */
esp_err_t audio_dispatcher_stop_uplink(void);

/**
 * @brief Tắt/mở tạm khung live của uplink mà không dừng uplink.
 *
 * Pre-roll đã được xả lúc start_uplink vẫn được giữ nguyên. Dùng khi loa phát
 * câu đáp sau wake word, để mic không thu tiếng vọng của chính loa.
 * stop_uplink() tự mở lại.
 */
void audio_dispatcher_set_uplink_muted(bool muted);

/**
 * @brief Chọn mic gửi lên server (0 = mic 1, 1 = mic 2), áp dụng từ khung kế tiếp.
 *
 * Server chỉ nhận mono. Mic được chọn mà đang im lặng (hỏng / không gắn) thì tự
 * dùng mic còn lại. Pre-roll cũng lưu theo mic đang chọn.
 */
void audio_dispatcher_set_uplink_mic(int mic);

/**
 * @brief Kiểm tra xem luồng uplink server có đang hoạt động hay không.
 */
bool audio_dispatcher_is_uplink_active(void);

/**
 * @brief Lấy số liệu thống kê luồng audio, mất frame và độ trễ.
 * 
 * @param stats Con trỏ cấu trúc nhận số liệu.
 */
void audio_dispatcher_get_stats(audio_dispatcher_stats_t *stats);

/**
 * @brief Đăng ký FreeRTOS Queue nhận streaming frames 20ms cho KWS Task.
 * 
 * @param kws_queue Handle Queue (mỗi phần tử AUDIO_DISPATCHER_KWS_ITEM_BYTES).
 * @return esp_err_t ESP_OK nếu thành công.
 */
esp_err_t audio_dispatcher_register_kws_queue(QueueHandle_t kws_queue);

/**
 * @brief Hủy đăng ký KWS Queue.
 */
void audio_dispatcher_unregister_kws_queue(void);

/**
 * @brief Giải phóng tài nguyên Audio Dispatcher.
 */
void audio_dispatcher_deinit(void);

#ifdef __cplusplus
}
#endif
