#pragma once

#include "esp_err.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*touch_sensor_cb_t)(void);

/**
 * @brief Khởi tạo driver cảm biến chạm kỹ thuật số (3 chân: VCC, GND, I/O).
 *        Mặc định kết nối chân I/O vào GPIO 10 trên ESP32-S3.
 *        Tích hợp bộ lọc chống rung (software debounce 40ms) và FreeRTOS task riêng.
 * 
 * @param on_touch Con trỏ hàm callback được gọi khi phát hiện chạm ngón tay.
 * @return esp_err_t ESP_OK nếu khởi tạo thành công.
 */
esp_err_t touch_sensor_init(touch_sensor_cb_t on_touch);

/**
 * @brief Kiểm tra trạng thái hiện tại của cảm biến chạm.
 * 
 * @return true nếu ngón tay đang chạm, false nếu không.
 */
bool touch_sensor_is_touched(void);

#ifdef __cplusplus
}
#endif

