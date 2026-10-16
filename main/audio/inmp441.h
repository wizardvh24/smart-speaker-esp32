#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "board_pins.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================
 * Cấu hình INMP441 GPIO (Ánh xạ từ board_pins.h)
 * ============================================================ */
#define MIC_I2S_BCLK_GPIO    BOARD_MIC_I2S_BCLK_GPIO
#define MIC_I2S_WS_GPIO      BOARD_MIC_I2S_WS_GPIO
#define MIC_I2S_DATA_GPIO    BOARD_MIC_I2S_DATA_GPIO

/* ============================================================
 * Cấu hình Audio
 * ============================================================ */
#define AUDIO_SAMPLE_RATE    BOARD_AUDIO_SAMPLE_RATE
#define I2S_SLOT_BITS        I2S_DATA_BIT_WIDTH_32BIT
#define AUDIO_BUFFER_SAMPLES 512

/**
 * @brief Khởi tạo kênh I2S RX cho microphone INMP441.
 * 
 * @return esp_err_t ESP_OK nếu thành công, ngược lại trả về mã lỗi.
 */
esp_err_t inmp441_init(void);

/**
 * @brief Tạo FreeRTOS task đọc dữ liệu mic liên tục và tính RMS/Peak.
 * 
 * @return esp_err_t ESP_OK nếu task được tạo thành công, ngược lại trả về mã lỗi.
 */
esp_err_t inmp441_start_task(void);

/**
 * @brief Lấy handle I2S RX channel hiện tại.
 * 
 * @return i2s_chan_handle_t Handle của rx channel.
 */
i2s_chan_handle_t inmp441_get_rx_channel(void);

#ifdef __cplusplus
}
#endif
