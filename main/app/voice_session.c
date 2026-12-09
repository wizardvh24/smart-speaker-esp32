#include "voice_session.h"
#include "audio_input.h"
#include "audio_output.h"
#include "audio_types.h"
#include "audio_dispatcher.h"
#include "voice_backend.h"
#include "ack_voices.h"
#include "sdkconfig.h"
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

// 32KB (~1s audio): dispatcher nạp pre-roll ngay lúc trigger nhưng PCM chỉ được
// gửi sau session_ready, nên buffer phải chịu được thời gian bắt tay với server.
#define MIC_RINGBUF_SIZE (32768)
// 2560 bytes = 1280 sample = 80ms: đúng trần một frame audio của ServerVika.
#define UPLINK_MAX_CHUNK (2560)
// Thời gian chờ server cho phép gửi PCM (session_ready).
#define SESSION_READY_TIMEOUT_MS (3000)
// Pre-roll mà dispatcher xả ra đầu mỗi phiên: 15 frame x 320 mẫu = 4800 mẫu (300ms).
// Dưới xa trần 25600 mẫu (1,6s) của ServerVika.
#define VOICE_PREROLL_SAMPLES     (AUDIO_DISPATCHER_PREROLL_FRAMES * AUDIO_DISPATCHER_FRAME_SAMPLES)

static TaskHandle_t send_task_handle = NULL;
static RingbufHandle_t mic_ringbuf = NULL;

static volatile bool is_capturing = false;
static volatile bool is_streaming = false;
static uint32_t session_duration_sec = 0;

// Lý do kết thúc đầu vào mic, dùng cho input_end của ServerVika.
static volatile voice_end_reason_t s_end_reason = VOICE_END_MANUAL;
// Điểm wake word của lần trigger hiện tại (0 nếu do nút bấm / cảm ứng).
static float s_wake_score = 0.0f;
// true nếu trigger kế tiếp đến từ wake word (đặt bởi voice_session_set_wake_score).
// Được "tiêu thụ" trong voice_session_handle_user_trigger().
static volatile bool s_trigger_from_wake = false;

// KWS Queue handle — được đặt từ main qua voice_session_set_kws_queue()
static QueueHandle_t s_kws_queue_handle = NULL;

// Phiên hiện tại bị hủy (ngắt lời): mic_send_task thoát mà không gửi input_end.
static volatile bool s_cancelled = false;

// Yêu cầu reset trạng thái KWS. KWS giờ có thể chạy cả lúc đang thu (ngắt lời),
// nên KHÔNG được gọi vika_v2_reset() từ task khác trong khi kws_task đang suy
// luận (đua dữ liệu trên tensor). kws_task tự reset khi thấy cờ này.
static volatile bool s_kws_reset_pending = false;

#ifdef CONFIG_VOICE_BARGEIN_CANCEL_WAIT_MS
#define BARGEIN_CANCEL_WAIT_MS CONFIG_VOICE_BARGEIN_CANCEL_WAIT_MS
#else
#define BARGEIN_CANCEL_WAIT_MS 800
#endif

bool voice_session_take_kws_reset(void)
{
    if (!s_kws_reset_pending) {
        return false;
    }
    s_kws_reset_pending = false;
    return true;
}

void voice_session_set_kws_queue(QueueHandle_t kws_queue)
{
    s_kws_queue_handle = kws_queue;
}

void voice_session_set_wake_score(float score)
{
    s_wake_score = score;
    s_trigger_from_wake = true;
}

#if CONFIG_VOICE_ACK_ENABLE
/*
 * Mở phiên rồi phát câu đáp ngẫu nhiên ("Có em"...) trước khi stream câu hỏi.
 *
 *   1. Tắt tạm khung live của uplink TRƯỚC khi mở uplink: start_uplink vẫn xả
 *      pre-roll (đang chứa "Vika ơi"), nhưng tiếng của loa sắp phát sẽ không
 *      lọt lên server.
 *   2. Mở phiên ngay (session_start) để handshake với server chạy song song với
 *      câu đáp, không cộng thêm độ trễ.
 *   3. Phát câu đáp; hàm phát chỉ trả về khi mẫu cuối đã ra khỏi loa.
 *   4. Chờ thêm một chút cho tiếng vọng trong phòng tắt hẳn, rồi mở mic.
 */
static esp_err_t voice_session_start_with_ack(uint32_t duration_sec)
{
    audio_dispatcher_set_uplink_muted(true);

    esp_err_t err = voice_session_start_recording(duration_sec);
    if (err != ESP_OK) {
        audio_dispatcher_set_uplink_muted(false);
        return err;
    }

    const ack_voice_t *v = ack_voice_pick();
    if (v != NULL) {
        ESP_LOGI(TAG, "-> Câu đáp: \"%s\" (%u ms)", v->text,
                 (unsigned)(v->samples * 1000 / AUDIO_SAMPLE_RATE_16K));
        if (audio_output_play_pcm(v->pcm, v->samples) != ESP_OK) {
            // Bị ngắt (người dùng bấm hủy) hoặc loa bận: phiên đã/đang được dừng,
            // không mở mic nữa.
            ESP_LOGW(TAG, "-> Câu đáp bị ngắt, không mở mic.");
            audio_dispatcher_set_uplink_muted(false);
            return ESP_ERR_INVALID_STATE;
        }
        vTaskDelay(pdMS_TO_TICKS(CONFIG_VOICE_ACK_ECHO_GUARD_MS));
    }

    audio_dispatcher_set_uplink_muted(false);
    ESP_LOGI(TAG, "-> Mic mở, đang nghe câu hỏi...");
    return ESP_OK;
}
#endif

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

    /* Mở phiên NGAY TRONG task này (không ở luồng gọi), để khi ngắt lời câu đáp
     * "Dạ" phát song song với việc chờ server kết thúc phiên cũ. Audio mic vẫn
     * chảy vào RingBuffer (≈1 s) trong lúc chờ, nên pre-roll không mất. */
    if (voice_backend_is_busy()) {
        ESP_LOGI(TAG, "Chờ server kết thúc phiên cũ trước khi mở phiên mới...");
        voice_backend_wait_idle(BARGEIN_CANCEL_WAIT_MS);
    }
    if (s_cancelled) {
        goto session_cleanup;   /* bị hủy tiếp trong lúc chờ */
    }
    esp_err_t begin_err = voice_backend_begin_turn(s_wake_score, VOICE_PREROLL_SAMPLES);
    if (begin_err != ESP_OK) {
        ESP_LOGE(TAG, "Không mở được phiên với server: %s", esp_err_to_name(begin_err));
        audio_dispatcher_stop_uplink();
        is_capturing = false;
        is_streaming = false;
        goto session_cleanup;
    }

    /* ServerVika cấm gửi PCM trước session_ready. Audio vẫn tiếp tục chảy vào
     * RingBuffer trong lúc chờ, nên pre-roll không bị lệch. */
    esp_err_t ready = voice_backend_wait_ready(SESSION_READY_TIMEOUT_MS);
    if (ready != ESP_OK) {
        ESP_LOGE(TAG, "Server không sẵn sàng (%s) — hủy phiên thu âm", esp_err_to_name(ready));
        audio_dispatcher_stop_uplink();
        is_capturing = false;
        is_streaming = false;
        goto session_cleanup;
    }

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

            /* Gửi ngay qua backend (không vTaskDelay để xả sạch buffer) */
            int bytes_sent = voice_backend_send_audio((const uint8_t *)item, item_size);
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
                s_end_reason = VOICE_END_LIMIT;
            }
        } else {
            /* RingBuffer đang trống: nếu capture đã kết thúc thì hoàn tất phiên gửi */
            if (!is_capturing) {
                ESP_LOGI(TAG, "All audio frames drained and sent successfully!");
                break;
            }
        }
    }

    /* Kết thúc đầu vào mic (ServerVika: input_end với final_seq/total_samples).
     * Phiên đã bị hủy (ngắt lời) thì không còn input_end. */
    if (!s_cancelled) {
        voice_backend_end_turn(s_end_reason);
    }

    is_streaming = false;

session_cleanup:

    ESP_LOGI(TAG, "==================================================");
    if (total_bytes_sent > 0) {
        ESP_LOGI(TAG, "Uplink hoàn tất: %lu bytes (%.2f giây audio)",
                 (unsigned long)total_bytes_sent,
                 (double)total_bytes_sent / 32000.0);
    } else {
        ESP_LOGW(TAG, "Uplink kết thúc mà không gửi được mẫu nào!");
    }
    ESP_LOGI(TAG, "==================================================");

    if (mic_ringbuf != NULL) {
        vRingbufferReset(mic_ringbuf);
    }

    // Reset KWS state để tái bắt đầu lắng nghe wake word (kws_task tự thực hiện)
    s_kws_reset_pending = true;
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

    if (!voice_backend_is_connected()) {
        ESP_LOGE(TAG, "Cannot start recording: backend not connected");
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

    /* 2. session_start được gửi trong mic_send_task (xem đầu task), trước mọi
     *    frame PCM. Pre-roll vẫn nằm trong RingBuffer nên không mất. */
    s_end_reason = VOICE_END_MANUAL;
    s_cancelled = false;

    /* 3. Bắt đầu luồng chuyển tiếp Single-Reader & Xả Pre-roll vào RingBuffer */
    is_capturing = true;
    is_streaming = true;
    audio_dispatcher_start_uplink(mic_ringbuf);
#if !CONFIG_VOICE_BARGEIN_WHILE_LISTENING
    // Không ngắt lời lúc đang thu: KWS nghỉ trong suốt phiên uplink.
    audio_dispatcher_unregister_kws_queue();
#endif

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

esp_err_t voice_session_stop_streaming_reason(voice_end_reason_t reason)
{
    s_end_reason = reason;
    audio_dispatcher_stop_uplink();
    is_capturing = false;
    s_kws_reset_pending = true;
    return ESP_OK;
}

/* Hủy phiên đang thu (ngắt lời): dừng uplink, bỏ phần chưa gửi, không input_end. */
static void voice_session_cancel_streaming(void)
{
    s_cancelled = true;
    audio_dispatcher_stop_uplink();
    is_capturing = false;
    is_streaming = false;
}

/* Chờ mic_send_task của phiên cũ thoát hẳn: phần dọn dẹp của nó reset
 * RingBuffer mic - nếu chạy trễ sẽ xóa mất pre-roll của phiên mới. */
static void wait_send_task_exit(uint32_t timeout_ms)
{
    const TickType_t t0 = xTaskGetTickCount();
    while (send_task_handle != NULL &&
           (xTaskGetTickCount() - t0) < pdMS_TO_TICKS(timeout_ms)) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (send_task_handle != NULL) {
        ESP_LOGW(TAG, "mic_send_task cũ chưa thoát sau %u ms", (unsigned)timeout_ms);
    }
}

esp_err_t voice_session_stop_streaming(void)
{
    return voice_session_stop_streaming_reason(VOICE_END_MANUAL);
}

bool voice_session_is_streaming(void)
{
    return is_streaming || is_capturing;
}

#if CONFIG_VOICE_BARGEIN_ENABLE
/*
 * Ngắt lời bằng wake word: người dùng nói "Vika ơi" khi đang có lượt (đang thu,
 * chờ server hoặc đang phát) -> bỏ lượt cũ, mở lượt mới ngay.
 *   1. Hủy phần thu đang dở (không input_end).
 *   2. voice_backend_cancel(): dừng loa NGAY + gửi cancel; backend bỏ mọi sự
 *      kiện / audio đến muộn của phiên cũ.
 *   3. Chờ loa tắt hẳn và mic_send_task cũ thoát (nó reset RingBuffer mic).
 *   4. Mở lượt mới như wake bình thường: câu đáp "Dạ..." phát ngay, còn
 *      mic_send_task mới tự chờ session_end của phiên cũ rồi mới session_start.
 */
static void voice_session_barge_in(void)
{
    ESP_LOGI(TAG, "-> Action: BARGE-IN bằng wake word: hủy lượt cũ, mở lượt mới");

    if (voice_session_is_streaming()) {
        voice_session_cancel_streaming();
    }
    voice_backend_cancel("barge_in");

    const TickType_t t0 = xTaskGetTickCount();
    while (audio_output_is_active() && (xTaskGetTickCount() - t0) < pdMS_TO_TICKS(400)) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    wait_send_task_exit(600);

#if CONFIG_VOICE_ACK_ENABLE
    voice_session_start_with_ack(15);
#else
    audio_output_play_listen_beep();
    vTaskDelay(pdMS_TO_TICKS(100));
    voice_session_start_recording(15);
#endif
}
#endif

void voice_session_handle_user_trigger(void)
{
    ESP_LOGI(TAG, "--------------------------------------------------");
    ESP_LOGI(TAG, "[TRIGGER] User Interaction Event received");

    // Tiêu thụ cờ nguồn trigger + điểm wake, để lần bấm nút sau không mang theo
    // điểm wake cũ.
    const bool from_wake = s_trigger_from_wake;
    s_trigger_from_wake = false;
    if (!from_wake) {
        s_wake_score = 0.0f;
    }

#if CONFIG_VOICE_BARGEIN_ENABLE
    // 0. Wake word trong lúc đang có lượt -> ưu tiên câu nói mới: hủy lượt cũ, mở lượt mới.
    if (from_wake && (voice_backend_is_busy() || audio_output_is_active() ||
                      voice_session_is_streaming())) {
        voice_session_barge_in();
        return;
    }
#endif

    // 1. Nếu loa đang phát (DOWNLINK ACTIVE) -> Dừng phát ngay (Barge-in / Stop Talking)!
    if (audio_output_is_active()) {
        ESP_LOGI(TAG, "-> Action: Barge-in! Stopping speaker playback immediately.");
        voice_backend_cancel("barge_in");
        // Nếu đang trong lúc phát câu đáp thì mic cũng đã mở phiên: dừng luôn,
        // kẻo câu hỏi bị stream vào một phiên vừa bị hủy.
        if (voice_session_is_streaming()) {
            voice_session_stop_streaming_reason(VOICE_END_MANUAL);
        }
        return;
    }

    // 2. Nếu mic đang thu âm -> Dừng thu ngay lập tức để chốt câu hỏi (Manual Stop)!
    if (voice_session_is_streaming()) {
        ESP_LOGI(TAG, "-> Action: Manual Stop! Finalizing mic recording to process STT.");
        voice_session_stop_streaming();
        return;
    }

    // 2b. Đang chờ server xử lý (đã gửi input_end, chưa có câu trả lời): hủy lượt.
    //     Trước đây rơi xuống nhánh 3 và mở phiên chồng lên phiên chưa kết thúc.
    if (voice_backend_is_busy()) {
        ESP_LOGI(TAG, "-> Action: Hủy lượt đang chờ server.");
        voice_backend_cancel("user_cancel");
        return;
    }

    // 3. Nếu đang ở trạng thái rảnh (IDLE) -> Mở mic, phát tiếng ting, bắt đầu thu âm!
    if (voice_backend_is_connected()) {
        ESP_LOGI(TAG, "-> Action: Starting new conversation session (Max 15s or Auto VAD stop).");
#if CONFIG_VOICE_ACK_ENABLE
        if (from_wake) {
            // Wake word: đáp "Có em"... trước rồi mới nghe.
            voice_session_start_with_ack(15);
            return;
        }
#endif
        // Nút bấm / cảm ứng: âm ting nốt C6 ngắn 80ms báo hiệu mic mở
        audio_output_play_listen_beep();
        vTaskDelay(pdMS_TO_TICKS(100)); // Nghỉ ngắn 100ms để âm ting kết thúc hoàn toàn trước khi mic mở
        voice_session_start_recording(15);
    } else {
        ESP_LOGW(TAG, "-> Ignored: backend chưa kết nối tới server!");
    }
}
