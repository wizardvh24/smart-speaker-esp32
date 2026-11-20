#include <stdio.h>
#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "wifi_manager.h"
#include "voice_backend.h"
#include "audio_output.h"
#include "audio_dispatcher.h"
#include "user_button.h"
#include "touch_sensor.h"
#include "volume_buttons.h"
#include "voice_session.h"
#include "vika_kws_v2.h"
#include "esp_heap_caps.h"
#if CONFIG_DEVICE_CONTROL_ENABLE
#include "control_channel.h"
#endif

static const char *TAG = "MAIN";

// Tensor Arena cấp phát động từ PSRAM để tránh chiếm internal SRAM.
// Kích thước cấu hình qua Component config -> ViKa KWS v2 -> Tensor arena size.
// Xem log "Arena used: N bytes" lúc khởi động để biết biên an toàn còn lại;
// model vika_stream_int8 dùng ít hơn run_001 (state 20.9 KB vs 64.2 KB).
#define KWS_TENSOR_ARENA_SIZE  (CONFIG_VIKA_V2_ARENA_KB * 1024)
static uint8_t *s_kws_tensor_arena = NULL;
static QueueHandle_t s_kws_queue = NULL;

static uint32_t s_kws_debug_frame_count = 0;
static float    s_kws_debug_max_score   = 0.0f;

static void kws_task(void *pvParameters)
{
    ESP_LOGI(TAG, "KWS Task running (Core 1, Priority 5, TinyML Streaming)");
    int16_t frame[AUDIO_DISPATCHER_FRAME_SAMPLES];
    vika_v2_result_t res;

    while (1) {
        if (xQueueReceive(s_kws_queue, frame, portMAX_DELAY) == pdTRUE) {
            vika_v2_status_t status = vika_v2_process_frame(frame, &res);

            s_kws_debug_frame_count++;

            // In log debug thời gian thực khi điểm số bắt đầu tăng (>= 0.10f)
            if (res.score >= 0.10f) {
                ESP_LOGI(TAG, "[KWS-SPIKE] frame=%lu score=%.4f hits=%d rms=%.5f",
                         (unsigned long)s_kws_debug_frame_count, res.score, res.consecutive_hits, res.audio_rms);
            }

            // In log debug mỗi 50 frames (~1 giây) để theo dõi RMS và score
            if (s_kws_debug_frame_count % 50 == 0) {
                if (res.score > s_kws_debug_max_score) s_kws_debug_max_score = res.score;
                ESP_LOGI(TAG, "[KWS] frame=%lu vad=%d rms=%.5f score=%.4f max_score=%.4f hits=%d cd=%d nn=%.2fms",
                         (unsigned long)s_kws_debug_frame_count,
                         (int)res.vad_active, res.audio_rms, res.score,
                         s_kws_debug_max_score,
                         res.consecutive_hits, res.cooldown_left,
                         res.nn_time_us / 1000.0f);
                s_kws_debug_max_score = 0.0f;
            }

            // Track max score even between log intervals
            if (res.score > s_kws_debug_max_score) s_kws_debug_max_score = res.score;

            if (status == VIKA_V2_DETECTED) {
                ESP_LOGI(TAG, "**************************************************");
                ESP_LOGI(TAG, "  >>> WAKE WORD DETECTED: 'ViKa' (Score: %.4f) <<<", res.score);
                ESP_LOGI(TAG, "  Timing: DSP=%.2fms, NN=%.2fms, Total=%.2fms",
                         res.dsp_time_us / 1000.0f,
                         res.nn_time_us / 1000.0f,
                         res.total_time_us / 1000.0f);
                ESP_LOGI(TAG, "**************************************************");

                // Xả sạch các frame còn sót trong queue để tránh trigger lặp
                xQueueReset(s_kws_queue);

                // Kích hoạt phiên hội thoại (phát âm ting, mở mic, kết nối server)
                voice_session_set_wake_score(res.score);
                voice_session_handle_user_trigger();
            }
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "==================================================");
    ESP_LOGI(TAG, " Smart Speaker ESP32-S3 (Push-to-Talk Mode)");
    ESP_LOGI(TAG, "==================================================");

    /* Kiểm tra dung lượng RAM & PSRAM khả dụng */
    ESP_LOGI(TAG, "Memory Diagnostic:");
    ESP_LOGI(TAG, "  Free Internal SRAM: %lu KB (Largest block: %lu KB)",
             (unsigned long)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned long)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
    ESP_LOGI(TAG, "  Free PSRAM (SPIRAM): %lu KB",
             (unsigned long)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));

    /* 1. Khởi động module Audio Output & MAX98357A I2S TX */
    audio_output_init();

    /* 2. Khởi tạo Voice Session RingBuffer trước khi Wi-Fi bật để đảm bảo bộ nhớ liền mạch */
    voice_session_init();

    /* 2. Khởi động Cảm biến chạm Touch (GPIO 10), Nút BOOT (GPIO 0) và Nút Vol+/Vol- (GPIO 1, 2) */
    ESP_LOGI(TAG, "[1/4] Initializing Controls (Touch GPIO 10, Vol+ GPIO 1, Vol- GPIO 2, BOOT GPIO 0)...");
    touch_sensor_init(voice_session_handle_user_trigger);
    user_button_init(voice_session_handle_user_trigger);
    volume_buttons_init(NULL);

    /* 3. Khởi động Single-Reader Audio Dispatcher (INMP441 mic + Pre-roll 300ms) */
    ESP_LOGI(TAG, "[2/5] Initializing Single-Reader Audio Dispatcher...");
    esp_err_t disp_ret = audio_dispatcher_init();
    if (disp_ret == ESP_OK) {
        ESP_LOGI(TAG, "[+] Audio Dispatcher initialized successfully!");
    } else {
        ESP_LOGE(TAG, "[-] Failed to initialize audio dispatcher: %d", disp_ret);
    }

    /* 3b. Khởi tạo Mô hình Wake Word ViKa KWS v2 (TFLite Micro) */
    ESP_LOGI(TAG, "[3/5] Initializing ViKa KWS v2 TinyML Engine...");
    s_kws_queue = xQueueCreate(8, AUDIO_DISPATCHER_FRAME_BYTES);
    if (s_kws_queue != NULL) {
        audio_dispatcher_register_kws_queue(s_kws_queue);
        // Cho voice_session biết handle queue để có thể re-register sau mỗi phiên
        voice_session_set_kws_queue(s_kws_queue);
    } else {
        ESP_LOGE(TAG, "Failed to allocate KWS Queue!");
    }

    // Cấp phát Tensor Arena — LUÔN ưu tiên SRAM nội, kể cả khi đã bật PSRAM:
    // inference chạy mỗi 20 ms và đọc/ghi activations + state tensor liên tục;
    // trên PSRAM cache miss làm inference chậm hơn và có thể trễ khung (giảm độ
    // nhạy wake). PSRAM chỉ là phương án dự phòng khi SRAM nội không đủ.
    // Kích thước phải sát nhu cầu thật của model (xem log "Arena used").
    bool arena_from_psram = false;
    s_kws_tensor_arena = (uint8_t *)heap_caps_aligned_alloc(16, KWS_TENSOR_ARENA_SIZE, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
#if CONFIG_SPIRAM
    if (s_kws_tensor_arena == NULL) {
        ESP_LOGW(TAG, "Internal SRAM alloc failed, falling back to PSRAM (KWS sẽ chậm hơn)...");
        s_kws_tensor_arena = (uint8_t *)heap_caps_aligned_alloc(16, KWS_TENSOR_ARENA_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        arena_from_psram = (s_kws_tensor_arena != NULL);
    }
#endif
    if (s_kws_tensor_arena == NULL) {
        ESP_LOGE(TAG, "[-] FATAL: Cannot allocate %u KB tensor arena!", (unsigned)(KWS_TENSOR_ARENA_SIZE / 1024));
        goto skip_kws;
    }

    {
        ESP_LOGI(TAG, "[+] Tensor arena: %u KB from %s",
                 (unsigned)(KWS_TENSOR_ARENA_SIZE / 1024),
                 arena_from_psram ? "PSRAM" : "Internal SRAM");

        // Tham số tuning lấy từ Kconfig (có default riêng cho từng model);
        // đổi trong Component config -> ViKa KWS v2.
        vika_v2_config_t kws_cfg;
        vika_v2_get_default_config(&kws_cfg);
        kws_cfg.tensor_arena = s_kws_tensor_arena;
        kws_cfg.tensor_arena_size = KWS_TENSOR_ARENA_SIZE;

        ESP_LOGI(TAG, "[+] KWS model: %s", vika_v2_model_name());

        esp_err_t kws_ret = vika_v2_init(&kws_cfg);
        if (kws_ret == ESP_OK) {
            BaseType_t kws_task_res = xTaskCreatePinnedToCore(
                kws_task,
                "kws_task",
                8192,
                NULL,
                5,
                NULL,
                1 // Pin to Core 1
            );
            if (kws_task_res == pdPASS) {
                ESP_LOGI(TAG, "[+] ViKa KWS v2 running on Core 1 (Priority 5, Arena: %u KB)",
                         (unsigned int)(KWS_TENSOR_ARENA_SIZE / 1024));
            } else {
                ESP_LOGE(TAG, "[-] Failed to spawn kws_task!");
            }
        } else {
            ESP_LOGE(TAG, "[-] Failed to initialize ViKa KWS v2: %d", kws_ret);
        }
    }
skip_kws:;

    /* 4. Khởi động kết nối Wi-Fi */
    {
        const size_t pre_wifi_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        ESP_LOGI(TAG, "Pre-WiFi Memory: Free SRAM: %lu KB (Largest: %lu KB)",
                 (unsigned long)(pre_wifi_free / 1024),
                 (unsigned long)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
        // Đã đo trên board này: 48 KB thì WiFi không cấp phát nổi frame auth
        // ("wifi:m f auth", reason=2); ~84 KB thì kết nối bình thường.
        if (pre_wifi_free < 64 * 1024) {
            ESP_LOGE(TAG, "!!! SRAM trước WiFi quá thấp (%lu KB) — WiFi gần như chắc chắn sẽ fail auth.",
                     (unsigned long)(pre_wifi_free / 1024));
            ESP_LOGE(TAG, "!!! Giảm CONFIG_VIKA_V2_ARENA_KB hoặc các buffer cấp phát lúc boot.");
        }
    }
    ESP_LOGI(TAG, "[4/5] Connecting to Wi-Fi...");
    esp_err_t wifi_ret = wifi_manager_init();
    if (wifi_ret != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi connection failed!");
        return;
    }
    ESP_LOGI(TAG, "Wi-Fi connected successfully.");

    /* 5. Khởi động WebSocket Client */
    ESP_LOGI(TAG, "[5/5] Initializing WebSocket Client... (Free SRAM: %lu, Largest block: %lu)",
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    ESP_LOGI(TAG, "[+] Voice backend: %s", voice_backend_name());
    if (voice_backend_init() == ESP_OK) {
        voice_backend_start();
    } else {
        ESP_LOGE(TAG, "Failed to initialize WebSocket client");
    }
    ESP_LOGI(TAG, "Post-backend Memory: Free SRAM: %lu KB (Largest: %lu KB)",
             (unsigned long)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned long)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));

#if CONFIG_DEVICE_CONTROL_ENABLE
    /* Kênh điều khiển thiết bị: độc lập với kênh thoại, lỗi chỉ log. */
    if (control_channel_start() != ESP_OK) {
        ESP_LOGE(TAG, "Kênh điều khiển thiết bị không khởi động được (thoại vẫn chạy bình thường)");
    }
    ESP_LOGI(TAG, "Post-control Memory: Free SRAM: %lu KB (Largest: %lu KB), PSRAM: %lu KB",
             (unsigned long)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned long)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned long)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
#endif

    ESP_LOGI(TAG, "==================================================");
    ESP_LOGI(TAG, "Smart Speaker Ready!");
    ESP_LOGI(TAG, "  - Wake Word: Say 'ViKa' to activate!");
    ESP_LOGI(TAG, "  - Touch (GPIO 10) or BOOT button to talk");
    ESP_LOGI(TAG, "  - Vol+ (GPIO 1) / Vol- (GPIO 2) to change volume");
    ESP_LOGI(TAG, "==================================================");
}
