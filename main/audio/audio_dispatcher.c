#include "audio_dispatcher.h"
#include "audio_input.h"
#include "audio_output.h"
#include "voice_session.h"
#include "audio_types.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "sdkconfig.h"
#include <string.h>

static const char *TAG = "DISPATCHER";

// Pre-roll Buffer: 15 khung x 320 mẫu x 2 bytes = 9,600 bytes (Internal SRAM)
static int16_t s_preroll_buf[AUDIO_DISPATCHER_PREROLL_FRAMES][AUDIO_DISPATCHER_FRAME_SAMPLES];
static uint32_t s_preroll_head = 0;
static uint32_t s_preroll_count = 0;
static portMUX_TYPE s_preroll_spinlock = portMUX_INITIALIZER_UNLOCKED;

// Handle Task
static TaskHandle_t s_reader_task_handle = NULL;

// Trạng thái hoạt động
static volatile bool s_is_running = false;
static volatile bool s_uplink_active = false;
// Khi true: KHONG day khung live len uplink (pre-roll da xa luc start_uplink van
// giu nguyen). Dung trong luc loa phat cau dap "Co em" de mic khong thu lai
// tieng cua chinh loa.
static volatile bool s_uplink_muted = false;
static RingbufHandle_t s_uplink_ringbuf = NULL;
static QueueHandle_t s_kws_queue = NULL;
// So khung live (khong mute) da gui uplink trong phien hien tai.
static uint32_t s_live_frames = 0;
// Khung 20 ms cua tung mic (static: khong de tren stack cua reader task)
static int16_t s_frame[AUDIO_INPUT_CHANNELS][AUDIO_DISPATCHER_FRAME_SAMPLES];
static volatile int s_uplink_mic = 0;

// Server chi nhan mono: khung cua mic dang chon, hoac mic con lai neu no im lang.
static const int16_t *uplink_frame(void)
{
#if AUDIO_INPUT_CHANNELS > 1
    const int m = s_uplink_mic;
    if (!audio_input_mic_alive(m) && audio_input_mic_alive(1 - m)) {
        return s_frame[1 - m];
    }
    return s_frame[m];
#else
    return s_frame[0];
#endif
}
#define BARGEIN_LISTEN_SKIP_FRAMES 50   // 1 s

// Thống kê hoạt động
static audio_dispatcher_stats_t s_stats;

/*
 * =========================================================================
 * Reader Task (Single-Reader từ I2S RX, Priority 6)
 * - Chuyên tâm đọc I2S RX DMA từ micro INMP441 đúng nhịp 20ms (320 mẫu).
 * - Lưu vào Pre-roll buffer xoay vòng (300ms gần nhất).
 * - Nếu luồng Uplink server đang bật: chuyển tiếp trực tiếp vào mic_ringbuf.
 * =========================================================================
 */
static void audio_dispatcher_reader_task(void *pvParameters)
{
    ESP_LOGI(TAG, "Audio Dispatcher Reader Task started (Priority 6, Single-Reader Mode)");

    while (s_is_running) {
#if CONFIG_VOICE_BARGEIN_ENABLE
        // Loa dang phat (va khong gui uplink): ha gain mic de tieng loa lot vao
        // khong cham bo gioi han / cat dinh - cat dinh lam meo ca giong nguoi goi
        // "Vika oi". KWS tu bu lai muc trong mien float (vika_v2_set_input_gain).
        // Dang gui uplink thi luon giu gain chuan cho server.
        {
            const float want = (audio_output_is_active() && !s_uplink_active)
                               ? (CONFIG_VOICE_BARGEIN_MIC_GAIN_X10 / 10.0f)
                               : audio_input_default_gain();
            if (want != audio_input_get_gain()) {
                ESP_LOGI(TAG, "[MIC] gain %.1fx -> %.1fx%s", audio_input_get_gain(), want,
                         want < audio_input_default_gain() ? " (loa dang phat)" : "");
                audio_input_set_gain(want);
            }
        }
#endif
        esp_err_t ret = audio_input_read(s_frame);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "audio_input_read warning: %s (%d)", esp_err_to_name(ret), ret);
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        s_stats.total_frames_captured++;
        const int16_t *const mono = uplink_frame();

        // 1. Cập nhật Pre-roll buffer xoay vòng (bảo vệ bằng spinlock)
        portENTER_CRITICAL(&s_preroll_spinlock);
        memcpy(s_preroll_buf[s_preroll_head], mono, AUDIO_DISPATCHER_FRAME_BYTES);
        s_preroll_head = (s_preroll_head + 1) % AUDIO_DISPATCHER_PREROLL_FRAMES;
        if (s_preroll_count < AUDIO_DISPATCHER_PREROLL_FRAMES) {
            s_preroll_count++;
        }
        portEXIT_CRITICAL(&s_preroll_spinlock);

        // 2. Phân phối sang Uplink Server RingBuffer (khi đang thu âm/hội thoại)
        if (s_uplink_active && s_uplink_muted) {
            // Dang phat cau dap: bo khung live (tieng vong cua loa), khong dua KWS.
            s_stats.uplink_muted_frames++;
        } else if (s_uplink_active && s_uplink_ringbuf != NULL) {
            BaseType_t rb_res = xRingbufferSend(
                s_uplink_ringbuf,
                mono,
                AUDIO_DISPATCHER_FRAME_BYTES,
                0 // Non-blocking để tuyệt đối không làm chậm nhịp đọc I2S
            );
            if (rb_res == pdTRUE) {
                s_stats.uplink_frames_sent++;
            } else {
                s_stats.uplink_dropped_frames++;
                if (s_stats.uplink_dropped_frames % 50 == 1) {
                    ESP_LOGW(TAG, "Uplink RingBuffer full! Dropped (%lu total)",
                             (unsigned long)s_stats.uplink_dropped_frames);
                }
            }
#if CONFIG_VOICE_BARGEIN_WHILE_LISTENING
            // Ngat loi luc dang thu cau hoi: khung van di uplink, dong thoi sang
            // KWS. Bo 1 s dau sau khi mo mic de "Vika oi" vua noi (con trong
            // trang thai mang KWS) khong kich lai.
            if (++s_live_frames > BARGEIN_LISTEN_SKIP_FRAMES && s_kws_queue != NULL) {
                xQueueSend(s_kws_queue, s_frame, 0);
            }
#endif
        } else if (s_kws_queue != NULL) {
            // 3. Phân phối sang KWS Queue khi rảnh (Idle Listening)
            // Non-blocking (0 timeout) để tuyệt đối không làm trễ nhịp I2S DMA
            xQueueSend(s_kws_queue, s_frame, 0);
        }
    }

    ESP_LOGI(TAG, "Audio Dispatcher Reader Task exiting...");
    s_reader_task_handle = NULL;
    vTaskDelete(NULL);
}

esp_err_t audio_dispatcher_init(void)
{
    if (s_is_running) {
        ESP_LOGW(TAG, "Audio Dispatcher already running");
        return ESP_OK;
    }

    ESP_LOGI(TAG, "==================================================");
    ESP_LOGI(TAG, "  Initializing Single-Reader Audio Dispatcher");
    ESP_LOGI(TAG, "==================================================");

    memset(&s_stats, 0, sizeof(s_stats));
    s_preroll_head = 0;
    s_preroll_count = 0;
    s_uplink_active = false;
    s_uplink_ringbuf = NULL;

    // 1. Khởi tạo phần cứng micro I2S RX
    ESP_ERROR_CHECK(audio_input_init());
    ESP_ERROR_CHECK(audio_input_start());

    s_is_running = true;

    // 2. Tạo I2S Reader Task (Priority 6 - Ưu tiên cao để không lỡ nhịp DMA)
    BaseType_t ret1 = xTaskCreate(
        audio_dispatcher_reader_task,
        "disp_reader_task",
        4096,
        NULL,
        6,
        &s_reader_task_handle
    );

    if (ret1 != pdPASS) {
        ESP_LOGE(TAG, "Failed to spawn Dispatcher reader task");
        audio_dispatcher_deinit();
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "[+] Audio Dispatcher running smoothly! Pre-roll buffer: %d frames (%.1fs)",
             AUDIO_DISPATCHER_PREROLL_FRAMES, (double)AUDIO_DISPATCHER_PREROLL_FRAMES * 0.02);
    return ESP_OK;
}

esp_err_t audio_dispatcher_start_uplink(RingbufHandle_t target_ringbuf)
{
    if (target_ringbuf == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    s_uplink_ringbuf = target_ringbuf;
    s_live_frames = 0;

    // Ngay lập tức xả toàn bộ Pre-roll buffer vào RingBuffer
    portENTER_CRITICAL(&s_preroll_spinlock);
    uint32_t count = s_preroll_count;
    uint32_t start_idx = (s_preroll_head + AUDIO_DISPATCHER_PREROLL_FRAMES - count) % AUDIO_DISPATCHER_PREROLL_FRAMES;

    uint32_t preroll_flushed_frames = 0;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t idx = (start_idx + i) % AUDIO_DISPATCHER_PREROLL_FRAMES;
        BaseType_t res = xRingbufferSend(
            target_ringbuf,
            s_preroll_buf[idx],
            AUDIO_DISPATCHER_FRAME_BYTES,
            0
        );
        if (res == pdTRUE) {
            preroll_flushed_frames++;
        }
    }
    s_uplink_active = true;
    portEXIT_CRITICAL(&s_preroll_spinlock);

    ESP_LOGI(TAG, "Uplink enabled: Flushed %lu Pre-roll frames (%.2fs) to server RingBuffer",
             (unsigned long)preroll_flushed_frames, (double)preroll_flushed_frames * 0.02);

    return ESP_OK;
}

void audio_dispatcher_set_uplink_muted(bool muted)
{
    s_uplink_muted = muted;
    ESP_LOGI(TAG, "Uplink live frames %s", muted ? "MUTED (dang phat cau dap)" : "UNMUTED");
}

void audio_dispatcher_set_uplink_mic(int mic)
{
    if (mic < 0 || mic >= AUDIO_INPUT_CHANNELS || mic == s_uplink_mic) {
        return;
    }
    s_uplink_mic = mic;
    ESP_LOGI(TAG, "Uplink dung mic %d", mic + 1);
}

esp_err_t audio_dispatcher_stop_uplink(void)
{
    s_uplink_muted = false;   // khong de mute bi dinh sang phien sau
    s_uplink_active = false;
    s_uplink_ringbuf = NULL;
    ESP_LOGI(TAG, "Uplink disabled.");
    return ESP_OK;
}

bool audio_dispatcher_is_uplink_active(void)
{
    return s_uplink_active;
}

void audio_dispatcher_get_stats(audio_dispatcher_stats_t *stats)
{
    if (stats != NULL) {
        *stats = s_stats;
    }
}

esp_err_t audio_dispatcher_register_kws_queue(QueueHandle_t kws_queue)
{
    s_kws_queue = kws_queue;
    ESP_LOGI(TAG, "KWS Queue registered to Audio Dispatcher");
    return ESP_OK;
}

void audio_dispatcher_unregister_kws_queue(void)
{
    s_kws_queue = NULL;
    ESP_LOGI(TAG, "KWS Queue unregistered from Audio Dispatcher");
}

void audio_dispatcher_deinit(void)
{
    s_is_running = false;
    s_uplink_active = false;

    audio_input_stop();
    audio_input_deinit();

    ESP_LOGI(TAG, "Audio Dispatcher deinitialized");
}
