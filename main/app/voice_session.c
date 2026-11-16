#include "voice_session.h"
#include "audio_input.h"
#include "audio_output.h"
#include "audio_types.h"
#include "audio_dispatcher.h"
#include "websocket_client.h"
#include "vika_kws_v2.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/ringbuf.h"
#include "esp_log.h"
#include "esp_heap_caps.h"

static const char *TAG = "VOICE";

#define MIC_RINGBUF_SIZE (12288)  // 12KB đệm RingBuffer nội bộ SRAM (~384ms audio, vừa khít 15 frames pre-roll)
#define UPLINK_MAX_CHUNK (1920)   // 60ms (1920 bytes) mỗi WebSocket frame - kích hoạt TCP immediate ACK

static TaskHandle_t send_task_handle = NULL;
static RingbufHandle_t mic_ringbuf = NULL;

static volatile bool is_capturing = false;
static volatile bool is_streaming = false;
static uint32_t session_duration_sec = 0;

// KWS Queue handle — được đặt từ main qua voice_session_set_kws_queue()
static QueueHandle_t s_kws_queue_handle = NULL;

void voice_session_set_kws_queue(QueueHandle_t kws_queue)
{
    s_kws_queue_handle = kws_queue;
}

esp_err_t voice_session_init(void)
{
    if (mic_ringbuf == NULL) {
        mic_ringbuf = xRingbufferCreate(MIC_RINGBUF_SIZE, RINGBUF_TYPE_BYTEBUF);
        if (mic_ringbuf != NULL) {
            ESP_LOGI(TAG, "Audio Uplink RingBuffer pre-allocated at boot (%d KB)", MIC_RINGBUF_SIZE / 1024);
        } else {
            ESP_LOGE(TAG, "Failed to pre-allocate Uplink RingBuffer at boot!");
            return ESP_ERR_NO_MEM;
        }
    }
    return ESP_OK;
}

/*
 * Task: mic_send_task (Priority 4)
 * Rút dữ liệu từ RingBuffer (bao gồm 600ms Pre-roll và live frames từ Single-Reader Dispatcher)
 * và gửi liên tục qua WebSocket lên server.
 */
static void mic_send_task(void *pvParameters)
{
    uint32_t total_bytes_sent = 0;
    uint32_t log_counter_bytes = 0;
    double sum_rms = 0.0;
    uint32_t rms_frames_count = 0;
    uint32_t target_bytes = (session_duration_sec > 0) ? (session_duration_sec * 32000) : 0;

    ESP_LOGI(TAG, "Mic WebSocket Send Task started (Drain Mode, Max Chunk %dB)", UPLINK_MAX_CHUNK);

    while (is_streaming) {
        size_t item_size = 0;
        /* Rút dữ liệu có sẵn trong RingBuffer (tối đa 3200 bytes = 100ms) */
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
            double frame_rms = sqrt((double)sum_sq / (double)sample_count);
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

            /* Kiểm tra nếu đạt giới hạn thời gian ghi âm */
            if (target_bytes > 0 && total_bytes_sent >= target_bytes && is_capturing) {
                ESP_LOGI(TAG, "Mic capture reached target: %lu bytes (%.2fs)",
                         (unsigned long)total_bytes_sent, (double)total_bytes_sent / 32000.0);
                audio_dispatcher_stop_uplink();
                is_capturing = false;
            }
        } else {
            /* RingBuffer đang trống: nếu capture đã kết thúc thì hoàn tất phiên gửi */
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
        vRingbufferReset(mic_ringbuf);
    }

    // Reset KWS state để tái bắt đầu lắng nghe wake word
    vika_v2_reset();
    // Đăng ký lại KWS queue vào dispatcher để tiếp tục idle listening
    if (s_kws_queue_handle != NULL) {
        audio_dispatcher_register_kws_queue(s_kws_queue_handle);
        ESP_LOGI(TAG, "[KWS] Queue re-registered, back to idle listening mode.");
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

    /* 1. Đảm bảo RingBuffer đã sẵn sàng và xóa sạch dữ liệu cũ */
    if (mic_ringbuf == NULL) {
        voice_session_init();
        if (mic_ringbuf == NULL) {
            ESP_LOGE(TAG, "Failed to initialize Uplink RingBuffer");
            return ESP_ERR_NO_MEM;
        }
    } else {
        vRingbufferReset(mic_ringbuf);
    }

    /* 2. Bắt đầu luồng chuyển tiếp Single-Reader & Xả Pre-roll vào RingBuffer */
    is_capturing = true;
    is_streaming = true;
    audio_dispatcher_start_uplink(mic_ringbuf);
    // Dừng feeding KWS queue trong suốt phiên uplink (Dispatcher đã handle bằng else-if
    // nhưng unregister để không lãng phí stack KWS task và tránh race condition)
    audio_dispatcher_unregister_kws_queue();

    /* 3. Gửi thông báo audio_start qua WebSocket */
    const char *audio_start_payload =
        "{\"type\":\"audio_start\",\"sample_rate\":16000,\"channels\":1,\"format\":\"pcm_s16le\"}";
    ESP_LOGI(TAG, "Sending audio_start JSON to server");
    websocket_client_send_text(audio_start_payload, strlen(audio_start_payload));

    /* 4. Khởi động Send task chuyển tiếp mạng */
    BaseType_t ret = xTaskCreate(
        mic_send_task,
        "mic_send_task",
        4096,
        NULL,
        4, // Priority mạng
        &send_task_handle
    );

    if (ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create mic send task");
        is_capturing = false;
        is_streaming = false;
        audio_dispatcher_stop_uplink();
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
    audio_dispatcher_stop_uplink();
    is_capturing = false;
    vika_v2_reset();
    return ESP_OK;
}

bool voice_session_is_streaming(void)
{
    return is_streaming || is_capturing;
}

void voice_session_handle_user_trigger(void)
{
    ESP_LOGI(TAG, "--------------------------------------------------");
    ESP_LOGI(TAG, "[TRIGGER] User Interaction Event received");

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
