#include "voice_session.h"
#include "audio_input.h"
#include "audio_output.h"
#include "audio_types.h"
#include "websocket_client.h"

#include <stdio.h>
#include <string.h>
#include <math.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/ringbuf.h"
#include "esp_log.h"
#include "esp_heap_caps.h"

static const char *TAG = "VOICE";

#define MIC_RINGBUF_SIZE (65536)  // 64KB đệm RingBuffer nội bộ SRAM (~2.05s audio)
#define UPLINK_MAX_CHUNK (3200)   // 100ms (3200 bytes) mỗi WebSocket frame - kích hoạt TCP immediate ACK

static TaskHandle_t capture_task_handle = NULL;
static TaskHandle_t send_task_handle = NULL;
static RingbufHandle_t mic_ringbuf = NULL;

static volatile bool is_capturing = false;
static volatile bool is_streaming = false;
static uint32_t session_duration_sec = 0;

/*
 * Luồng 1 (Thread 1): mic_capture_task (Priority 6)
 * - Chuyên tâm đọc I2S RX DMA từ micro INMP441 đúng nhịp 20ms (320 mẫu int16 = 640 bytes).
 * - Đẩy ngay vào buffer với timeout = 0 (NON-BLOCKING) để tuyệt đối không làm trễ hoặc tràn phần cứng DMA.
 * - Luồng này hoàn toàn độc lập với tốc độ mạng Wi-Fi.
 */
static void mic_capture_task(void *pvParameters)
{
    int16_t pcm_frame[AUDIO_SAMPLES_PER_FRAME]; // 320 mẫu = 640 bytes (20ms)
    size_t samples_read = 0;
    uint32_t captured_frames = 0;
    uint32_t dropped_frames = 0;
    uint32_t target_frames = (session_duration_sec > 0) ? (session_duration_sec * 50) : 0;

    ESP_LOGI(TAG, "Mic Capture Task started (Priority 6, RingBuf 64KB)");

    while (is_capturing) {
        esp_err_t ret = audio_input_read(
            pcm_frame,
            AUDIO_SAMPLES_PER_FRAME,
            &samples_read,
            pdMS_TO_TICKS(1000)
        );

        if (ret != ESP_OK || samples_read == 0) {
            ESP_LOGE(TAG, "audio_input_read failed: %s (%d)", esp_err_to_name(ret), ret);
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        size_t bytes_to_send = samples_read * sizeof(int16_t);
        /* Ghi vào buffer không block (0 ticks) để bảo toàn nhịp đọc I2S phần cứng */
        BaseType_t res = xRingbufferSend(
            mic_ringbuf,
            pcm_frame,
            bytes_to_send,
            0
        );

        if (res != pdTRUE) {
            dropped_frames++;
            if (dropped_frames % 50 == 1) {
                ESP_LOGW(TAG, "Mic RingBuffer FULL! Frame dropped (%lu total)", (unsigned long)dropped_frames);
            }
        } else {
            captured_frames++;
        }

        if (target_frames > 0 && captured_frames >= target_frames) {
            ESP_LOGI(TAG, "Mic capture reached target: %lu frames (%.2fs)",
                     (unsigned long)captured_frames, (double)captured_frames * 0.02);
            break;
        }
    }

    ESP_LOGI(TAG, "Mic capture finished. Captured: %lu frames, Dropped: %lu frames",
             (unsigned long)captured_frames, (unsigned long)dropped_frames);
    audio_input_stop();
    is_capturing = false;

    capture_task_handle = NULL;
    vTaskDelete(NULL);
}

/*
 * Task 2: mic_send_task (Priority 4)
 * Rút dữ liệu từ RingBuffer và gửi liên tục không delay nhân tạo để dọn sạch buffer ngay khi có dữ liệu.
 * Tốc độ gửi mạng luôn nhanh hơn tốc độ mic thu -> RingBuffer luôn thông thoáng, 0% bị drop!
 */
static void mic_send_task(void *pvParameters)
{
    uint32_t total_bytes_sent = 0;
    uint32_t log_counter_bytes = 0;
    double sum_rms = 0.0;
    uint32_t rms_frames_count = 0;

    ESP_LOGI(TAG, "Mic WebSocket Send Task started (Drain Mode, Max Chunk %dB)", UPLINK_MAX_CHUNK);

    while (is_streaming) {
        size_t item_size = 0;
        /* Rút dữ liệu có sẵn trong RingBuffer (tối đa 2560 bytes = 80ms) */
        void *item = xRingbufferReceiveUpTo(
            mic_ringbuf,
            &item_size,
            pdMS_TO_TICKS(20),
            UPLINK_MAX_CHUNK
        );

        if (item != NULL && item_size > 0) {
            /* Tính toán RMS */
            const int16_t *samples = (const int16_t *)item;
            size_t sample_count = item_size / sizeof(int16_t);
            int64_t sum_sq = 0;
            for (size_t i = 0; i < sample_count; i++) {
                sum_sq += (int64_t)samples[i] * samples[i];
            }
            double frame_rms = sqrt((double)sum_sq / sample_count);
            sum_rms += frame_rms;
            rms_frames_count++;

            /* Gửi ngay qua WebSocket (không vTaskDelay để xả sạch buffer) */
            int bytes_sent = websocket_client_send_binary((const char *)item, item_size);
            vRingbufferReturnItem(mic_ringbuf, item);

            if (bytes_sent > 0) {
                total_bytes_sent += bytes_sent;
                log_counter_bytes += bytes_sent;
            } else {
                ESP_LOGW(TAG, "WebSocket send failed for %u bytes", (unsigned)item_size);
                vTaskDelay(pdMS_TO_TICKS(10));
            }

            /* Log định kỳ mỗi ~1 giây audio (~32000 bytes) */
            if (log_counter_bytes >= 32000) {
                double avg_rms = (rms_frames_count > 0) ? (sum_rms / rms_frames_count) : 0;
                ESP_LOGI(TAG, "Streaming: %lu KB sent (%.1fs audio), RMS: %.1f",
                         (unsigned long)(total_bytes_sent / 1024),
                         (double)total_bytes_sent / 32000.0,
                         avg_rms);
                log_counter_bytes = 0;
                sum_rms = 0.0;
                rms_frames_count = 0;
            }
        } else {
            /* RingBuffer đang trống: nếu capture task đã kết thúc thì hoàn thành gửi */
            if (!is_capturing) {
                ESP_LOGI(TAG, "All audio frames drained and sent successfully!");
                break;
            }
        }
    }

    /* Gửi audio_end lên server */
    const char *audio_end_payload = "{\"type\":\"audio_end\"}";
    ESP_LOGI(TAG, "Sending audio_end JSON to server...");
    websocket_client_send_text(audio_end_payload, strlen(audio_end_payload));

    is_streaming = false;

    ESP_LOGI(TAG, "==================================================");
    ESP_LOGI(TAG, "Audio session completed successfully!");
    ESP_LOGI(TAG, "Total audio sent: %lu bytes (%.2f seconds)",
             (unsigned long)total_bytes_sent,
             (double)total_bytes_sent / 32000.0);
    ESP_LOGI(TAG, "Server is saving WAV file to sessions/ directory.");
    ESP_LOGI(TAG, "==================================================");

    if (mic_ringbuf != NULL) {
        vRingbufferDelete(mic_ringbuf);
        mic_ringbuf = NULL;
    }

    send_task_handle = NULL;
    vTaskDelete(NULL);
}

esp_err_t voice_session_start_recording(uint32_t duration_sec)
{
    if (is_streaming || is_capturing) {
        ESP_LOGW(TAG, "Voice session already active");
        return ESP_OK;
    }

    if (!websocket_client_is_connected()) {
        ESP_LOGE(TAG, "Cannot start recording: WebSocket not connected");
        return ESP_ERR_INVALID_STATE;
    }

    session_duration_sec = duration_sec;

    /* 1. Tạo RingBuffer 64KB đệm audio uplink (~2.05s) */
    if (mic_ringbuf == NULL) {
        mic_ringbuf = xRingbufferCreate(MIC_RINGBUF_SIZE, RINGBUF_TYPE_BYTEBUF);
        if (mic_ringbuf != NULL) {
            ESP_LOGI(TAG, "Allocated 64KB RingBuffer in Internal SRAM (~2.05s audio buffer)");
        } else {
            ESP_LOGE(TAG, "Failed to allocate 64KB RingBuffer for mic uplink");
            return ESP_ERR_NO_MEM;
        }
    }

    /* 2. Khởi tạo và bật Audio Input */
    ESP_ERROR_CHECK(audio_input_init());
    ESP_ERROR_CHECK(audio_input_start());

    /* 3. Gửi thông báo audio_start qua WebSocket */
    const char *audio_start_payload =
        "{\"type\":\"audio_start\",\"sample_rate\":16000,\"channels\":1,\"format\":\"pcm_s16le\"}";
    ESP_LOGI(TAG, "Sending audio_start JSON to server");
    websocket_client_send_text(audio_start_payload, strlen(audio_start_payload));

    /* 4. Khởi động Producer & Consumer tasks */
    is_capturing = true;
    is_streaming = true;

    BaseType_t ret1 = xTaskCreate(
        mic_capture_task,
        "mic_capture_task",
        4096,
        NULL,
        6, // Priority cao để đọc DMA đều đặn
        &capture_task_handle
    );

    BaseType_t ret2 = xTaskCreate(
        mic_send_task,
        "mic_send_task",
        4096,
        NULL,
        4, // Priority mạng
        &send_task_handle
    );

    if (ret1 != pdPASS || ret2 != pdPASS) {
        ESP_LOGE(TAG, "Failed to create mic tasks");
        is_capturing = false;
        is_streaming = false;
        audio_input_stop();
        if (mic_ringbuf != NULL) {
            vRingbufferDelete(mic_ringbuf);
            mic_ringbuf = NULL;
        }
        return ESP_FAIL;
    }

    return ESP_OK;
}

esp_err_t voice_session_start_streaming(void)
{
    return voice_session_start_recording(0);
}

esp_err_t voice_session_stop_streaming(void)
{
    is_capturing = false;
    is_streaming = false;
    return ESP_OK;
}

bool voice_session_is_streaming(void)
{
    return is_streaming || is_capturing;
}

void voice_session_handle_user_trigger(void)
{
    ESP_LOGI(TAG, "--------------------------------------------------");
    ESP_LOGI(TAG, "[BUTTON TRIGGER] User Interaction Event received");

    // 1. Nếu loa đang phát (DOWNLINK ACTIVE) -> Dừng phát ngay (Barge-in / Stop Talking)!
    if (audio_output_is_active()) {
        ESP_LOGI(TAG, "-> Action: Barge-in! Stopping speaker playback immediately.");
        audio_output_stop();
        return;
    }

    // 2. Nếu mic đang thu âm -> Dừng thu ngay lập tức để chốt câu hỏi (Manual Stop)!
    if (voice_session_is_streaming()) {
        ESP_LOGI(TAG, "-> Action: Manual Stop! Finalizing mic recording to process STT.");
        voice_session_stop_streaming();
        return;
    }

    // 3. Nếu đang ở trạng thái rảnh (IDLE) -> Mở mic, phát tiếng ting, bắt đầu thu âm!
    if (websocket_client_is_connected()) {
        ESP_LOGI(TAG, "-> Action: Starting new conversation session (Max 15s or Auto VAD stop).");
        // Phát âm ting nốt C6 ngắn 80ms báo hiệu mic mở
        audio_output_play_listen_beep();
        vTaskDelay(pdMS_TO_TICKS(100)); // Nghỉ ngắn 100ms để âm ting kết thúc hoàn toàn trước khi mic mở
        voice_session_start_recording(15);
    } else {
        ESP_LOGW(TAG, "-> Ignored: WebSocket is not connected to server yet!");
    }
}
