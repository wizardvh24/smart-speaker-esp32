#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "audio_types.h"
#include "sdkconfig.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Số mic: mic 1 = kênh trái (chỉ số 0), mic 2 = kênh phải (chỉ số 1). */
#if CONFIG_MIC2_ENABLE
#define AUDIO_INPUT_CHANNELS 2
#else
#define AUDIO_INPUT_CHANNELS 1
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
 * @brief Đọc một khung 20 ms PCM 16-bit của từng mic.
 *
 * @param dest dest[0] = mic 1, dest[1] = mic 2 (nếu có), mỗi mic 320 mẫu liền nhau.
 * @return ESP_OK nếu đọc đủ khung.
 */
esp_err_t audio_input_read(int16_t dest[AUDIO_INPUT_CHANNELS][AUDIO_SAMPLES_PER_FRAME]);

/**
 * @brief Mic có đang cho tín hiệu thật và ổn định (5 s liên tục) không.
 *        Mic không gắn / đứt dây / lỏng dây trả về false ngay từ khung mất tín hiệu.
 */
bool audio_input_mic_alive(int mic);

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
