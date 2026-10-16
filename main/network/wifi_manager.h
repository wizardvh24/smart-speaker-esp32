#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Khởi tạo NVS, Netif, Event Loop và kết nối Wi-Fi Station mode (blocking).
 * 
 * @return esp_err_t ESP_OK nếu kết nối thành công và nhận được IP, ESP_FAIL nếu thất bại.
 */
esp_err_t wifi_manager_init(void);

#ifdef __cplusplus
}
#endif