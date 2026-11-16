#include "volume_buttons.h"
#include "board_pins.h"
#include "audio_output.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"

static const char *TAG = "VOL_BTN";

#define VOL_STEP_DELTA         0.10f   // Mỗi lần nhấn tăng/giảm 10%
#define DEBOUNCE_TICKS         2       // 2 chu kỳ * 20ms = 40ms debounce
#define HOLD_REPEAT_THRESHOLD  15      // Giữ > 300ms thì bắt đầu kích hoạt lặp
#define HOLD_REPEAT_INTERVAL   8       // Mỗi 160ms tăng/giảm tiếp khi vẫn giữ nút

static volume_btn_cb_t s_on_change_cb = NULL;
static TaskHandle_t s_vol_task_handle = NULL;

static void volume_buttons_task(void *pvParameters)
{
    uint32_t up_press_count = 0;
    uint32_t down_press_count = 0;
    bool up_active = false;
    bool down_active = false;

    ESP_LOGI(TAG, "Volume Buttons Task started (Vol+: GPIO %d, Vol-: GPIO %d, Active HIGH, Pulled DOWN to GND)",
             BOARD_VOL_UP_GPIO, BOARD_VOL_DOWN_GPIO);

    while (1) {
        int up_level = gpio_get_level(BOARD_VOL_UP_GPIO);
        int down_level = gpio_get_level(BOARD_VOL_DOWN_GPIO);

        /* --- Xử lý nút Tăng Âm Lượng (Vol+) - Mức 1 (3.3V) khi bấm --- */
        if (up_level == 1) {
            up_press_count++;
            // Lần nhấn đầu tiên (Debounce đạt 40ms)
            if (up_press_count == DEBOUNCE_TICKS && !up_active) {
                up_active = true;
                float new_vol = audio_output_adjust_volume(+VOL_STEP_DELTA);
                if (s_on_change_cb != NULL) {
                    s_on_change_cb(new_vol);
                }
            }
            // Nhấn giữ (Auto Repeat khi giữ lâu)
            else if (up_press_count > HOLD_REPEAT_THRESHOLD &&
                     ((up_press_count - HOLD_REPEAT_THRESHOLD) % HOLD_REPEAT_INTERVAL == 0)) {
                float new_vol = audio_output_adjust_volume(+VOL_STEP_DELTA);
                if (s_on_change_cb != NULL) {
                    s_on_change_cb(new_vol);
                }
            }
        } else {
            up_press_count = 0;
            up_active = false;
        }

        /* --- Xử lý nút Giảm Âm Lượng (Vol-) - Mức 1 (3.3V) khi bấm --- */
        if (down_level == 1) {
            down_press_count++;
            // Lần nhấn đầu tiên (Debounce đạt 40ms)
            if (down_press_count == DEBOUNCE_TICKS && !down_active) {
                down_active = true;
                float new_vol = audio_output_adjust_volume(-VOL_STEP_DELTA);
                if (s_on_change_cb != NULL) {
                    s_on_change_cb(new_vol);
                }
            }
            // Nhấn giữ (Auto Repeat khi giữ lâu)
            else if (down_press_count > HOLD_REPEAT_THRESHOLD &&
                     ((down_press_count - HOLD_REPEAT_THRESHOLD) % HOLD_REPEAT_INTERVAL == 0)) {
                float new_vol = audio_output_adjust_volume(-VOL_STEP_DELTA);
                if (s_on_change_cb != NULL) {
                    s_on_change_cb(new_vol);
                }
            }
        } else {
            down_press_count = 0;
            down_active = false;
        }

        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

esp_err_t volume_buttons_init(volume_btn_cb_t on_change)
{
    s_on_change_cb = on_change;

    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << BOARD_VOL_UP_GPIO) | (1ULL << BOARD_VOL_DOWN_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,  // Kéo trở nội PULL-DOWN về 0V (Mức thấp mặc định)
        .intr_type = GPIO_INTR_DISABLE,
    };

    esp_err_t ret = gpio_config(&io_conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to configure Volume GPIOs (%d, %d): %s",
                 BOARD_VOL_UP_GPIO, BOARD_VOL_DOWN_GPIO, esp_err_to_name(ret));
        return ret;
    }

    BaseType_t task_ret = xTaskCreate(
        volume_buttons_task,
        "vol_btn_task",
        3072,
        NULL,
        5,
        &s_vol_task_handle
    );

    if (task_ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create volume buttons task");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Volume Buttons initialized successfully (Vol+: GPIO %d, Vol-: GPIO %d, Initial: %.0f%%)",
             BOARD_VOL_UP_GPIO, BOARD_VOL_DOWN_GPIO, audio_output_get_volume() * 100.0f);
    return ESP_OK;
}

