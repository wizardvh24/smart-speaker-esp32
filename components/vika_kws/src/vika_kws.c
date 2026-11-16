#include "vika_kws.h"
#include "vika_features.h"
#include "vika_nn.h"
#include "esp_timer.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "vika_kws";

static const vika_kws_config_t s_default_config = {
    .threshold = 0.55f,               // Ngưỡng phát hiện ViKa
    .patience = 2,                    // Cần 2 lần vượt ngưỡng để kích hoạt
    .cooldown_frames = 15,            // Cooldown ~3.0s chống kích hoạt lặp
    .vad_energy_threshold = 0.008f    // Lọc ồn nền phòng tĩnh
};

static vika_kws_config_t s_current_config;
static int s_hit_history[3] = {0, 0, 0};
static int s_consecutive_hits = 0;
static int s_cooldown_left = 0;
static bool s_is_initialized = false;

// Bộ đệm đặc trưng tĩnh [40 Mel bins][75 Frames] (12 KB)
static float s_logmel_feature_buf[VIKA_FEATURE_BINS][VIKA_FEATURE_FRAMES];

esp_err_t vika_kws_init(void) {
    return vika_kws_init_with_config(&s_default_config);
}

esp_err_t vika_kws_init_with_config(const vika_kws_config_t *config) {
    if (config == NULL) {
        s_current_config = s_default_config;
    } else {
        s_current_config = *config;
    }

    ESP_LOGI(TAG, "Initializing ViKa KWS Adapter (Run 001 DS-CNN 1.5s Zero-PSRAM)...");
    ESP_LOGI(TAG, "Config: threshold=%.4f, patience=%d, cooldown=%d frames, vad_gate=%.3f",
             s_current_config.threshold, s_current_config.patience,
             s_current_config.cooldown_frames, s_current_config.vad_energy_threshold);

    vika_features_init();

    esp_err_t ret = vika_nn_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Neural network initialization failed with code %d", ret);
        return ret;
    }

    vika_kws_reset();
    s_is_initialized = true;
    ESP_LOGI(TAG, "ViKa KWS Adapter initialized successfully (Zero-PSRAM)");
    return ESP_OK;
}

void vika_kws_reset(void) {
    s_hit_history[0] = 0;
    s_hit_history[1] = 0;
    s_hit_history[2] = 0;
    s_consecutive_hits = 0;
    s_cooldown_left = 0;
    vika_nn_reset_state();
}

const vika_kws_config_t* vika_kws_get_config(void) {
    return &s_current_config;
}

void vika_kws_deinit(void) {
    vika_nn_deinit();
    vika_kws_reset();
    s_is_initialized = false;
    ESP_LOGI(TAG, "ViKa KWS Adapter deinitialized");
}

vika_kws_status_t vika_kws_process_audio(const int16_t *pcm16, size_t sample_count, vika_kws_result_t *result) {
    if (!s_is_initialized) {
        ESP_LOGE(TAG, "vika_kws_process_audio called before init!");
        if (result != NULL) {
            memset(result, 0, sizeof(vika_kws_result_t));
            result->status = VIKA_KWS_ERROR;
        }
        return VIKA_KWS_ERROR;
    }

    if (pcm16 == NULL || sample_count < VIKA_AUDIO_WINDOW_SAMPLES) {
        ESP_LOGE(TAG, "Invalid audio buffer pointer or count < %d", VIKA_AUDIO_WINDOW_SAMPLES);
        if (result != NULL) {
            memset(result, 0, sizeof(vika_kws_result_t));
            result->status = VIKA_KWS_ERROR;
        }
        return VIKA_KWS_ERROR;
    }

    int64_t t_total_start = esp_timer_get_time();

    // 1. Kiểm tra năng lượng âm thanh qua VAD Gate
    float rms = vika_audio_calculate_rms(pcm16, sample_count);
    bool vad_active = (rms >= s_current_config.vad_energy_threshold);

    if (!vad_active) {
        if (s_cooldown_left > 0) {
            s_cooldown_left--;
        }
        s_hit_history[0] = s_hit_history[1];
        s_hit_history[1] = s_hit_history[2];
        s_hit_history[2] = 0;
        s_consecutive_hits = 0;

        if (result != NULL) {
            result->status = VIKA_KWS_NO_DETECTION;
            result->score = 0.0f;
            result->consecutive_hits = 0;
            result->cooldown_left = s_cooldown_left;
            result->audio_rms = rms;
            result->vad_active = false;
            result->dsp_time_us = 0;
            result->nn_time_us = 0;
            result->total_time_us = esp_timer_get_time() - t_total_start;
        }
        return VIKA_KWS_NO_DETECTION;
    }

    // 2. Trích xuất đặc trưng Log-Mel Spectrogram (40 Mel bins x 75 frames)
    int64_t t_dsp_start = esp_timer_get_time();
    vika_features_extract(pcm16, sample_count, s_logmel_feature_buf);
    int64_t dsp_time_us = esp_timer_get_time() - t_dsp_start;

    // 3. Suy luận mạng neural (DS-CNN forward pass)
    vika_nn_output_t nn_out;
    esp_err_t err = vika_nn_forward(s_logmel_feature_buf, &nn_out);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Forward inference failed with code %d", err);
        if (result != NULL) {
            memset(result, 0, sizeof(vika_kws_result_t));
            result->status = VIKA_KWS_ERROR;
        }
        return VIKA_KWS_ERROR;
    }

    // 4. Cơ chế xác nhận & Cooldown
    vika_kws_status_t final_status = VIKA_KWS_NO_DETECTION;

    if (s_cooldown_left > 0) {
        s_cooldown_left--;
        s_hit_history[0] = 0;
        s_hit_history[1] = 0;
        s_hit_history[2] = 0;
        s_consecutive_hits = 0;
        final_status = VIKA_KWS_NO_DETECTION;
    } else {
        int hit = (nn_out.prob_vika >= s_current_config.threshold) ? 1 : 0;
        s_hit_history[0] = s_hit_history[1];
        s_hit_history[1] = s_hit_history[2];
        s_hit_history[2] = hit;

        int total_hits = s_hit_history[0] + s_hit_history[1] + s_hit_history[2];
        s_consecutive_hits = total_hits;

        if (total_hits >= s_current_config.patience) {
            final_status = VIKA_KWS_DETECTED;
            s_hit_history[0] = 0;
            s_hit_history[1] = 0;
            s_hit_history[2] = 0;
            s_consecutive_hits = 0;
            s_cooldown_left = s_current_config.cooldown_frames;
        } else {
            final_status = VIKA_KWS_NO_DETECTION;
        }
    }

    if (result != NULL) {
        result->status = final_status;
        result->score = nn_out.prob_vika;
        result->consecutive_hits = s_consecutive_hits;
        result->cooldown_left = s_cooldown_left;
        result->audio_rms = rms;
        result->vad_active = true;
        result->dsp_time_us = dsp_time_us;
        result->nn_time_us = nn_out.inference_time_us;
        result->total_time_us = esp_timer_get_time() - t_total_start;
    }

    return final_status;
}
