#pragma once

#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "audio_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Khởi tạo phần cứng Audio Input (I2S RX cho INMP441).
 * 
 * @return esp_err_t ESP_OK nếu khởi tạo thành công.
 */
esp_err_t audio_input_init(void);

/**
 * @brief Bắt đầu kênh Audio Input (kích hoạt I2S RX channel).
 * 
 * @return esp_err_t ESP_OK nếu thành công.
 */
esp_err_t audio_input_start(void);

/**
 * @brief Đọc các mẫu âm thanh PCM 16-bit (S16LE) mono từ mic.
 * 
 * @param dest Con trỏ tới bộ đệm int16_t nhận dữ liệu.
 * @param samples_count Số lượng mẫu cần đọc (ví dụ: 320 mẫu cho frame 20ms).
 * @param samples_read Con trỏ lưu số mẫu thực tế đọc được.
 * @param ticks_to_wait Thời gian chờ (FreeRTOS ticks).
 * @return esp_err_t ESP_OK nếu đọc thành công.
 */
esp_err_t audio_input_read(int16_t *dest, size_t samples_count, size_t *samples_read, TickType_t ticks_to_wait);

/**
 * @brief Tạm dừng kênh Audio Input.
 * 
 * @return esp_err_t ESP_OK nếu thành công.
 */
esp_err_t audio_input_stop(void);

/**
 * @brief Giải phóng tài nguyên Audio Input.
 * 
 * @return esp_err_t ESP_OK nếu thành công.
 */
esp_err_t audio_input_deinit(void);

/**
 * @brief Đổi gain số của mic (áp dụng từ khung đọc kế tiếp). Hạ thấp khi loa
 *        đang phát để tiếng loa lọt vào mic không chạm bộ giới hạn / cắt đỉnh.
 */
void  audio_input_set_gain(float gain);
float audio_input_get_gain(void);
/** Gain mặc định (khi loa im) - mức mà KWS được huấn luyện quen. */
float audio_input_default_gain(void);

#ifdef __cplusplus
}
#endif
