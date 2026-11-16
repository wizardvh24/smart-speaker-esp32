#include "touch_sensor.h"
#include "board_pins.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"

static const char *TAG = "TOUCH";

static touch_sensor_cb_t s_on_touch_cb = NULL;
static TaskHandle_t s_touch_task_handle = NULL;
static volatile bool s_is_currently_touched = false;

static void touch_sensor_task(void *pvParameters)
{
    bool last_state = false; // Default false (untouched, level 0)
    uint32_t touch_count = 0;

    ESP_LOGI(TAG, "Touch Sensor Task started (Monitoring GPIO %d, Active HIGH, Debounce 40ms)", BOARD_TOUCH_SENSOR_GPIO);

    while (1) {
        int level = gpio_get_level(BOARD_TOUCH_SENSOR_GPIO);

        if (level == 1) {
            // Touch detecting (High level 3.3V)
            touch_count++;
            s_is_currently_touched = true;

            // 2 cycles * 20ms = 40ms debounce to completely eliminate electromagnetic interference noise pulses
            if (touch_count == 2 && last_state == false) {
                last_state = true;
                ESP_LOGI(TAG, "[TOUCH DETECTED] Finger touched sensor on GPIO %d!", BOARD_TOUCH_SENSOR_GPIO);
                if (s_on_touch_cb != NULL) {
                    s_on_touch_cb();
                }
            }
        } else {
            // Released finger (Low level 0V)
            touch_count = 0;
            last_state = false;
            s_is_currently_touched = false;
        }

        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

esp_err_t touch_sensor_init(touch_sensor_cb_t on_touch)
{
    s_on_touch_cb = on_touch;

    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << BOARD_TOUCH_SENSOR_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,  // Pull down to GND to prevent floating voltage
        .intr_type = GPIO_INTR_DISABLE,
    };

    esp_err_t ret = gpio_config(&io_conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to configure GPIO %d for touch: %s", BOARD_TOUCH_SENSOR_GPIO, esp_err_to_name(ret));
        return ret;
    }

    BaseType_t task_ret = xTaskCreate(
        touch_sensor_task,
        "touch_task",
        3072,
        NULL,
        5,
        &s_touch_task_handle
    );

    if (task_ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create touch sensor task");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Digital Touch Sensor (GPIO %d) initialized successfully!", BOARD_TOUCH_SENSOR_GPIO);
    return ESP_OK;
}

bool touch_sensor_is_touched(void)
{
    return s_is_currently_touched;
}

