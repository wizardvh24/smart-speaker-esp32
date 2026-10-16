#include "user_button.h"
#include "board_pins.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"

static const char *TAG = "BUTTON";

static user_button_cb_t s_on_press_cb = NULL;
static TaskHandle_t s_button_task_handle = NULL;

static void button_task(void *pvParameters)
{
    bool last_state = true; // Mức cao (1) là nhả (do Pull-up), mức thấp (0) là nhấn
    uint32_t press_count = 0;

    ESP_LOGI(TAG, "User Button task started (Monitoring GPIO %d, Debounce 50ms)", BOARD_USER_BUTTON_GPIO);

    while (1) {
        int level = gpio_get_level(BOARD_USER_BUTTON_GPIO);

        if (level == 0) {
            // Đang nhấn nút
            press_count++;
            // 3 chu kỳ * 20ms = 60ms debounce liên tục để loại trừ hoàn toàn tia lửa điện rung phím
            if (press_count == 3 && last_state == true) {
                last_state = false;
                ESP_LOGI(TAG, "BOOT Button PRESSED!");
                if (s_on_press_cb != NULL) {
                    s_on_press_cb();
                }
            }
        } else {
            // Đã nhả nút
            press_count = 0;
            last_state = true;
        }

        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

esp_err_t user_button_init(user_button_cb_t on_press)
{
    s_on_press_cb = on_press;

    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << BOARD_USER_BUTTON_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };

    esp_err_t ret = gpio_config(&io_conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to configure GPIO %d: %s", BOARD_USER_BUTTON_GPIO, esp_err_to_name(ret));
        return ret;
    }

    BaseType_t task_ret = xTaskCreate(
        button_task,
        "button_task",
        3072,
        NULL,
        5,
        &s_button_task_handle
    );

    if (task_ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create button FreeRTOS task");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "BOOT Button (GPIO %d) driver initialized successfully", BOARD_USER_BUTTON_GPIO);
    return ESP_OK;
}
