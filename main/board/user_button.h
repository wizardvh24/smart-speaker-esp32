#pragma once

#include "esp_err.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*user_button_cb_t)(void);

/**
 * @brief Khởi tạo driver nút bấm vật lý (Mặc định nút BOOT GPIO 0 trên ESP32-S3).
 *        Tích hợp bộ lọc chống rung (software debounce 50ms) và chạy FreeRTOS task riêng.
 * 
 * @param on_press Con trỏ hàm callback được gọi khi người dùng nhấn nút.
 * @return esp_err_t ESP_OK nếu khởi tạo thành công.
 */
esp_err_t user_button_init(user_button_cb_t on_press);

#ifdef __cplusplus
}
#endif
