#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WS_SERVER_URI "ws://192.168.88.64:8765"

/**
 * @brief Khởi tạo WebSocket client (cấu hình URI, buffer, event handler).
 * 
 * @return esp_err_t ESP_OK nếu khởi tạo thành công.
 */
esp_err_t websocket_client_init(void);

/**
 * @brief Bắt đầu kết nối WebSocket tới server.
 * 
 * @return esp_err_t ESP_OK nếu bắt đầu kết nối thành công.
 */
esp_err_t websocket_client_start(void);

/**
 * @brief Kiểm tra trạng thái kết nối WebSocket.
 * 
 * @return true nếu đã kết nối, false nếu mất kết nối.
 */
bool websocket_client_is_connected(void);

/**
 * @brief Gửi chuỗi text qua WebSocket.
 * 
 * @param text Dữ liệu chuỗi cần gửi.
 * @param len Độ dài chuỗi (nếu <= 0 sẽ tự tính strlen).
 * @return int Số byte gửi thành công, hoặc < 0 nếu lỗi.
 */
int websocket_client_send_text(const char *text, int len);

/**
 * @brief Gửi dữ liệu binary qua WebSocket.
 * 
 * @param data Con trỏ dữ liệu binary.
 * @param len Độ dài dữ liệu (bytes).
 * @return int Số byte gửi thành công, hoặc < 0 nếu lỗi.
 */
int websocket_client_send_binary(const char *data, int len);

/**
 * @brief Gửi một khung binary kiểm thử (Milestone 5) để kiểm tra round-trip.
 * 
 * @param size Kích thước frame (mặc định 256 bytes).
 * @return esp_err_t ESP_OK nếu gửi thành công.
 */
esp_err_t websocket_client_send_test_frame(size_t size);

/**
 * @brief Dừng WebSocket client.
 */
void websocket_client_stop(void);

#ifdef __cplusplus
}
#endif
