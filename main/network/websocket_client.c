#include "websocket_client.h"
#include "voice_session.h"
#include "audio_output.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_websocket_client.h"

static const char *TAG = "WS";

static esp_websocket_client_handle_t ws_client = NULL;
static bool is_connected = false;

#define DEFAULT_BINARY_TEST_SIZE 256

esp_err_t websocket_client_send_test_frame(size_t size)
{
    if (ws_client == NULL || !is_connected) {
        ESP_LOGE(TAG, "Cannot send binary test frame: client not connected");
        return ESP_ERR_INVALID_STATE;
    }

    if (size == 0) {
        size = DEFAULT_BINARY_TEST_SIZE;
    }

    uint8_t *test_buf = malloc(size);
    if (!test_buf) {
        ESP_LOGE(TAG, "Failed to allocate memory for binary test frame");
        return ESP_ERR_NO_MEM;
    }

    /* Tạo dữ liệu tuần tự 0x00, 0x01, 0x02, ... */
    for (size_t i = 0; i < size; i++) {
        test_buf[i] = (uint8_t)(i & 0xFF);
    }

    ESP_LOGI(TAG, "Sending binary test frame, size=%u", (unsigned int)size);
    int sent = esp_websocket_client_send_bin(ws_client, (const char *)test_buf, size, portMAX_DELAY);
    free(test_buf);

    return (sent > 0) ? ESP_OK : ESP_FAIL;
}

static void websocket_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data)
{
    esp_websocket_event_data_t *data = (esp_websocket_event_data_t *)event_data;

    switch (event_id) {
    case WEBSOCKET_EVENT_CONNECTED:
        is_connected = true;
        ESP_LOGI(TAG, "Connected to server: %s", WS_SERVER_URI);

        /* Milestone 4: Gửi session_start ngay khi kết nối */
        {
            const char *start_payload =
                "{\"type\":\"session_start\",\"device_id\":\"esp32-001\","
                "\"sample_rate\":16000,\"channels\":1,\"format\":\"pcm_s16le\"}";

            ESP_LOGI(TAG, "Sending session_start");
            esp_websocket_client_send_text(ws_client, start_payload, strlen(start_payload), portMAX_DELAY);
        }
        break;

    case WEBSOCKET_EVENT_DISCONNECTED:
        is_connected = false;
        ESP_LOGW(TAG, "Disconnected from server");
        if (voice_session_is_streaming()) {
            voice_session_stop_streaming();
        }
        break;

    case WEBSOCKET_EVENT_DATA:
        if (data->op_code == 0x01) { // Text frame
            ESP_LOGI(TAG, "Received text (len=%d): %.*s", data->data_len, data->data_len, (char *)data->data_ptr);

            // Kiểm tra session_ack
            if (strstr((char *)data->data_ptr, "session_ack") != NULL) {
                ESP_LOGI(TAG, "session_ack received");

                // Gửi tiếp ping để kiểm tra round-trip
                const char *ping_payload = "{\"type\":\"ping\"}";
                ESP_LOGI(TAG, "Sending ping");
                esp_websocket_client_send_text(ws_client, ping_payload, strlen(ping_payload), portMAX_DELAY);
            }
            // Kiểm tra pong phản hồi
            else if (strstr((char *)data->data_ptr, "pong") != NULL) {
                ESP_LOGI(TAG, "pong received");
                ESP_LOGI(TAG, "WebSocket handshake test successful (Milestone 4 PASSED)");

                /* Milestone 5: Bắt đầu gửi Binary Test Frame */
                ESP_LOGI(TAG, "----------------------------------------");
                ESP_LOGI(TAG, "Starting Milestone 5: Binary Loopback Test");
                websocket_client_send_test_frame(DEFAULT_BINARY_TEST_SIZE);
            }
            // Milestone 9: Nhận kết quả Speech-to-Text từ Server
            else if (strstr((char *)data->data_ptr, "stt_result") != NULL) {
                ESP_LOGI(TAG, "==================================================");
                ESP_LOGI(TAG, "[MILESTONE 9] STT Result received from Server:");
                ESP_LOGI(TAG, "%.*s", data->data_len, (char *)data->data_ptr);
                ESP_LOGI(TAG, "==================================================");
            }
            // Milestone 10: Nhận phản hồi câu trả lời từ AI (LLM Engine)
            else if (strstr((char *)data->data_ptr, "llm_result") != NULL) {
                ESP_LOGI(TAG, "==================================================");
                ESP_LOGI(TAG, "[MILESTONE 10] AI LLM Response received from Server:");
                ESP_LOGI(TAG, "%.*s", data->data_len, (char *)data->data_ptr);
                ESP_LOGI(TAG, "==================================================");
            }
            // Milestone 11: Nhận thông báo âm thanh tổng hợp sẵn sàng (TTS Ready)
            else if (strstr((char *)data->data_ptr, "tts_ready") != NULL) {
                ESP_LOGI(TAG, "==================================================");
                ESP_LOGI(TAG, "[MILESTONE 11] TTS Audio Ready from Server:");
                ESP_LOGI(TAG, "%.*s", data->data_len, (char *)data->data_ptr);
                ESP_LOGI(TAG, "==================================================");
            }
            // Milestone 12: Bắt đầu nhận luồng PCM Audio Downlink từ Server
            else if (strstr((char *)data->data_ptr, "audio_downlink_start") != NULL ||
                     (strstr((char *)data->data_ptr, "audio_start") != NULL && !voice_session_is_streaming())) {
                ESP_LOGI(TAG, "==================================================");
                ESP_LOGI(TAG, "[MILESTONE 12] Audio Downlink START received:");
                ESP_LOGI(TAG, "%.*s", data->data_len, (char *)data->data_ptr);
                ESP_LOGI(TAG, "==================================================");

                uint32_t expected_bytes = 0;
                char *ptr = strstr((char *)data->data_ptr, "\"total_bytes\":");
                if (ptr) {
                    expected_bytes = (uint32_t)strtoul(ptr + 14, NULL, 10);
                } else {
                    ptr = strstr((char *)data->data_ptr, "\"pcm_bytes\":");
                    if (ptr) {
                        expected_bytes = (uint32_t)strtoul(ptr + 12, NULL, 10);
                    }
                }
                audio_output_start(expected_bytes);
            }
            // Milestone 12: Kết thúc nhận luồng PCM Audio Downlink từ Server
            else if (strstr((char *)data->data_ptr, "audio_downlink_end") != NULL ||
                     (strstr((char *)data->data_ptr, "audio_end") != NULL && audio_output_is_active())) {
                ESP_LOGI(TAG, "==================================================");
                ESP_LOGI(TAG, "[MILESTONE 12] Audio Downlink END received:");
                ESP_LOGI(TAG, "%.*s", data->data_len, (char *)data->data_ptr);
                ESP_LOGI(TAG, "==================================================");
                audio_output_stop();
            }
            // Auto VAD End-of-Speech: Server yêu cầu dừng thu âm sớm khi người dùng đã dứt câu
            else if (strstr((char *)data->data_ptr, "stop_recording") != NULL) {
                ESP_LOGI(TAG, "==================================================");
                ESP_LOGI(TAG, "[AUTO VAD] Server detected End-of-Speech! Stopping recording...");
                ESP_LOGI(TAG, "==================================================");
                if (voice_session_is_streaming()) {
                    voice_session_stop_streaming();
                }
            }
        } else if (data->op_code == 0x02) { // Binary frame
            /* Chỉ kiểm tra loopback nếu là test frame (256 bytes) và KHÔNG trong phiên downlink */
            if (data->data_len == DEFAULT_BINARY_TEST_SIZE && !voice_session_is_streaming() && !audio_output_is_active()) {
                ESP_LOGI(TAG, "Binary frame received, size=%d", data->data_len);

                /* Milestone 5: Kiểm tra tính toàn vẹn của dữ liệu echo back */
                bool integrity_ok = true;
                const uint8_t *payload = (const uint8_t *)data->data_ptr;
                for (int i = 0; i < data->data_len; i++) {
                    if (payload[i] != (uint8_t)(i & 0xFF)) {
                        integrity_ok = false;
                        ESP_LOGE(TAG, "Byte mismatch at index %d: expected 0x%02X, got 0x%02X",
                                 i, (uint8_t)(i & 0xFF), payload[i]);
                        break;
                    }
                }

                if (integrity_ok) {
                    ESP_LOGI(TAG, "Binary frame data integrity verified successfully!");
                    ESP_LOGI(TAG, "Milestone 5 (Binary loopback test) PASSED!");
                    ESP_LOGI(TAG, "==================================================");
                    ESP_LOGI(TAG, "   SMART SPEAKER READY!");
                    ESP_LOGI(TAG, "   >>> Press BOOT button (GPIO 0) to talk to AI! <<<");
                    ESP_LOGI(TAG, "==================================================");

                    /* Phát âm chime báo hiệu hệ thống đã sẵn sàng tương tác */
                    audio_output_play_chime();
                } else {
                    ESP_LOGW(TAG, "Binary frame content mismatch!");
                }
            } else if (audio_output_is_active()) {
                /* Milestone 12 & 13: Tiếp nhận gói PCM Audio Downlink từ Server và phát ra loa */
                audio_output_write(data->data_ptr, data->data_len);
            }
        }
        break;

    case WEBSOCKET_EVENT_ERROR:
        ESP_LOGE(TAG, "WebSocket error occurred");
        break;

    default:
        break;
    }
}

static SemaphoreHandle_t s_send_mutex = NULL;

esp_err_t websocket_client_init(void)
{
    if (s_send_mutex == NULL) {
        s_send_mutex = xSemaphoreCreateMutex();
    }

    esp_websocket_client_config_t ws_cfg = {
        .uri = WS_SERVER_URI,
        .buffer_size = 16384,
        .network_timeout_ms = 10000,
        .reconnect_timeout_ms = 5000,
        .ping_interval_sec = 20,
    };

    ESP_LOGI(TAG, "Initializing WebSocket client...");
    ws_client = esp_websocket_client_init(&ws_cfg);
    if (ws_client == NULL) {
        ESP_LOGE(TAG, "Failed to initialize WebSocket client handle");
        return ESP_FAIL;
    }

    esp_err_t ret = esp_websocket_register_events(ws_client, WEBSOCKET_EVENT_ANY, websocket_event_handler, (void *)ws_client);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to register WebSocket events: %s", esp_err_to_name(ret));
        return ret;
    }

    return ESP_OK;
}

esp_err_t websocket_client_start(void)
{
    if (ws_client == NULL) {
        ESP_LOGE(TAG, "WebSocket client not initialized");
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGI(TAG, "Connecting to %s", WS_SERVER_URI);
    return esp_websocket_client_start(ws_client);
}

bool websocket_client_is_connected(void)
{
    return is_connected;
}

int websocket_client_send_text(const char *text, int len)
{
    if (ws_client == NULL || !is_connected) {
        return -1;
    }
    int send_len = (len <= 0) ? strlen(text) : len;
    int res = -1;
    if (s_send_mutex && xSemaphoreTake(s_send_mutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
        res = esp_websocket_client_send_text(ws_client, text, send_len, pdMS_TO_TICKS(3000));
        xSemaphoreGive(s_send_mutex);
    }
    return res;
}

int websocket_client_send_binary(const char *data, int len)
{
    if (ws_client == NULL || !is_connected || data == NULL || len <= 0) {
        return -1;
    }
    int res = -1;
    if (s_send_mutex && xSemaphoreTake(s_send_mutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
        res = esp_websocket_client_send_bin(ws_client, data, len, pdMS_TO_TICKS(3000));
        xSemaphoreGive(s_send_mutex);
    }
    return res;
}

void websocket_client_stop(void)
{
    if (ws_client != NULL) {
        esp_websocket_client_stop(ws_client);
        esp_websocket_client_destroy(ws_client);
        ws_client = NULL;
        is_connected = false;
        ESP_LOGI(TAG, "WebSocket client stopped");
    }
}
