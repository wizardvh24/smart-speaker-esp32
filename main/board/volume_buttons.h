                                                    #pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*volume_btn_cb_t)(float new_volume);

/**
 * @brief Khởi tạo driver cho 2 nút bấm vật lý tăng/giảm âm lượng (Mặc định mức thấp - Active HIGH):
 *        - Nút Tăng Âm Lượng (Vol+): GPIO 1 (Kéo trở nội PULL-DOWN về 0V, bấm nối lên 3.3V).
 *        - Nút Giảm Âm Lượng (Vol-): GPIO 2 (Kéo trở nội PULL-DOWN về 0V, bấm nối lên 3.3V).
 *        - Mỗi lần nhấn: thay đổi 10% (0.10f) âm lượng.
 *        - Hỗ trợ nhấn giữ (Repeat) để tăng/giảm liên tục.
 * 
 * @param on_change Con trỏ hàm callback khi âm lượng thay đổi (có thể truyền NULL).
 * @return esp_err_t ESP_OK nếu thành công.
 */
esp_err_t volume_buttons_init(volume_btn_cb_t on_change);

#ifdef __cplusplus
}
#endif

