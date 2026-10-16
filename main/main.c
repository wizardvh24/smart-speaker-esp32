#include <stdio.h>
#include "esp_log.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "wifi_manager.h"
#include "websocket_client.h"
#include "audio_output.h"
#include "user_button.h"
#include "voice_session.h"

static const char *TAG = "MAIN";

void app_main(void)
{
    ESP_LOGI(TAG, "========================================");
    ESP_LOGI(TAG, " Smart Speaker ESP32");
    ESP_LOGI(TAG, " Milestone 14 - Push-to-Talk & Full Loop");
    ESP_LOGI(TAG, "========================================");

    /* 1. Khởi động module Audio Output & MAX98357A I2S TX */
    audio_output_init();

    /* 2. Khởi động nút bấm vật lý BOOT (GPIO 0) */
    ESP_LOGI(TAG, "[1/3] Initializing BOOT button driver...");
    user_button_init(voice_session_handle_user_trigger);

    /* 3. Khởi động kết nối Wi-Fi */
    ESP_LOGI(TAG, "[2/3] Connecting to Wi-Fi...");
    esp_err_t wifi_ret = wifi_manager_init();
    if (wifi_ret != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi connection failed!");
        return;
    }

    ESP_LOGI(TAG, "Wi-Fi connected successfully.");

    /* 4. Khởi động WebSocket Client */
    ESP_LOGI(TAG, "[3/3] Initializing WebSocket Client...");
    if (websocket_client_init() == ESP_OK) {
        websocket_client_start();
    } else {
        ESP_LOGE(TAG, "Failed to initialize WebSocket client");
    }

    ESP_LOGI(TAG, "Main task initialization completed. Waiting for BOOT button press!");
}
