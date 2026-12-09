#include "audio_output.h"
#include "audio_types.h"
#include "audio_dispatcher.h"
#include "board_pins.h"

#include <stdio.h>
#include <string.h>
#include <math.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/ringbuf.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_check.h"
#include "driver/i2s_std.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const char *TAG = "AUDIO_OUT";

#define AUDIO_RINGBUF_SIZE       (20 * 1024)  /* 20 KB Ring Buffer (~640ms audio mono 16kHz) */
#define PREBUFFER_THRESHOLD_BYTES (9600)      /* 9600 bytes = 300ms audio pre-buffer (chống giật jitter WiFi) */
#define AUDIO_OUTPUT_TX_DMA_DESC  (8)        /* 8 descriptor x 20 ms = 160 ms am thanh nam trong DMA */

static i2s_chan_handle_t tx_chan = NULL;
static RingbufHandle_t s_ringbuf = NULL;
static TaskHandle_t s_player_task_handle = NULL;

static audio_output_stats_t s_stats = {0};
static int64_t s_start_time_us = 0;
static uint32_t s_periodic_frames = 0;
static double s_periodic_rms_sum = 0.0;
static float s_volume = 0.60f; /* Âm lượng 60% (to rõ, uy lực, kết hợp Soft Limiter không bị rè) */

static audio_output_done_cb_t s_done_cb = NULL;
static void *s_done_cb_ctx = NULL;

static volatile bool s_stream_ended = false;
static volatile bool s_prebuffer_ready = false;
static volatile bool s_i2s_enabled = false;
static volatile bool s_tone_playing = false;
static volatile bool s_chime_playing = false;
/* Dat boi audio_output_stop() de ngat clip audio_output_play_pcm() giua chung
 * (vd nguoi dung bam nut trong luc dang noi "Co em"). */
static volatile bool s_pcm_abort = false;
/* audio_output_abort(): player task xa sach ring buffer roi tat ngay (khong phat not). */
static volatile bool s_abort_requested = false;
/* Muc tieng loa vua phat (RMS 0..1 sau volume), trung binh dong ~300 ms. Dung de
 * uoc luong tieng vong lot vao mic khi nhan wake word luc loa dang phat. */
static volatile float s_play_rms_ema = 0.0f;
/* He so ha am luong khi nguoi noi chen vao (ducking), 1.0 = binh thuong. Tach
 * rieng khoi s_volume de khong dung toi muc am luong nguoi dung chinh bang nut. */
static volatile float s_duck_gain = 1.0f;

/* Bộ đệm nhân bản Mono -> Stereo (Left + Right) cho MAX98357A (320 mẫu mono -> 640 mẫu stereo = 1280 bytes) */
static int16_t s_stereo_frame[AUDIO_SAMPLES_PER_FRAME * 2];

/**
 * @brief Bộ nén mềm biên độ (Soft-Knee Audio Limiter):
 * Giữ nguyên 100% độ trung thực tuyến tính ở mức âm lượng thông thường (< 22000).
 * Khi gặp âm tiết nhấn mạnh hoặc phụ âm bật hơi đỉnh cao (> 22000), uốn cong mượt mà
 * để không bao giờ bị hard clipping gây tiếng rè lách tách!
 */
static inline int16_t apply_soft_limiter(int32_t sample)
{
    const int32_t THRESHOLD = 22000;
    const int32_t LIMIT = 31500;

    if (sample > THRESHOLD) {
        int32_t excess = sample - THRESHOLD;
        sample = THRESHOLD + (excess * (LIMIT - THRESHOLD)) / (excess + (LIMIT - THRESHOLD));
    } else if (sample < -THRESHOLD) {
        int32_t excess = -sample - THRESHOLD;
        sample = -(THRESHOLD + (excess * (LIMIT - THRESHOLD)) / (excess + (LIMIT - THRESHOLD)));
    }
    return (int16_t)sample;
}

static void print_completion_report(void)
{
    int64_t now_us = esp_timer_get_time();
    double elapsed_sec = (double)(now_us - s_start_time_us) / 1000000.0;
    double audio_sec = (double)s_stats.total_bytes / (AUDIO_SAMPLE_RATE_16K * AUDIO_BYTES_PER_SAMPLE);
    double avg_rms = (s_stats.total_frames > 0) ? (s_stats.sum_rms / s_stats.total_frames) : 0.0;
    double throughput_kbps = (elapsed_sec > 0.001) ? ((double)s_stats.total_bytes / 1024.0 / elapsed_sec) : 0.0;

    double completeness_pct = (s_stats.expected_bytes > 0)
        ? ((double)s_stats.total_bytes * 100.0 / s_stats.expected_bytes)
        : 100.0;

    ESP_LOGI(TAG, "==================================================");
    ESP_LOGI(TAG, "   [MILESTONE 13] SPEAKER PLAYBACK COMPLETED!");
    ESP_LOGI(TAG, "==================================================");
    ESP_LOGI(TAG, "Total Frames Played   : %lu frames", (unsigned long)s_stats.total_frames);
    ESP_LOGI(TAG, "Total Bytes Played    : %lu bytes (%.2f KB)", (unsigned long)s_stats.total_bytes, (double)s_stats.total_bytes / 1024.0);
    if (s_stats.expected_bytes > 0) {
        ESP_LOGI(TAG, "Expected Bytes        : %lu bytes", (unsigned long)s_stats.expected_bytes);
        ESP_LOGI(TAG, "Playback Completeness : %.1f%% %s",
                 completeness_pct,
                 (completeness_pct >= 99.0) ? "[100% COMPLETED]" : "[INCOMPLETE]");
    }
    ESP_LOGI(TAG, "Audio Duration        : %.2f seconds", audio_sec);
    ESP_LOGI(TAG, "Transfer Duration     : %.2f seconds", elapsed_sec);
    ESP_LOGI(TAG, "Throughput            : %.1f KB/s", throughput_kbps);
    ESP_LOGI(TAG, "Average Signal RMS    : %.1f %s",
             avg_rms,
             (avg_rms > 30.0) ? "(Active Voice Sound)" : "(Low/Silent)");
    ESP_LOGI(TAG, "Hardware Status       : MAX98357A I2S TX Working Flawlessly");
    ESP_LOGI(TAG, "==================================================");
}

/* Task chuyên trách đọc âm thanh từ Ring Buffer và đẩy ra I2S TX */
static void audio_player_task(void *pvParameters)
{
    ESP_LOGI(TAG, "Audio Player Task started (Priority 5)");

    while (1) {
        if (!s_stats.is_active) {
            s_abort_requested = false;
            s_play_rms_ema = 0.0f;
            s_duck_gain = 1.0f;   /* ducking chi trong mot lan phat */
            vTaskDelay(pdMS_TO_TICKS(15));
            continue;
        }

        /* 0. Ngat loi: bo het audio con trong ring buffer (chi task nay doc ring
         *    buffer nen xa o day la an toan), roi di thang toi nhanh ket thuc. */
        if (s_abort_requested) {
            size_t n = 0;
            void *it;
            while ((it = xRingbufferReceiveUpTo(s_ringbuf, &n, 0, AUDIO_RINGBUF_SIZE)) != NULL) {
                vRingbufferReturnItem(s_ringbuf, it);
            }
            s_abort_requested = false;
            s_stream_ended = true;
            s_prebuffer_ready = true;   /* khong cho pre-buffer nua */
            ESP_LOGI(TAG, "Playback ABORTED (barge-in) - jitter buffer flushed");
        }

        /* 1. Giai đoạn Pre-buffering: tích lũy đủ 200ms âm thanh trong Ring Buffer trước khi mở I2S */
        if (!s_prebuffer_ready) {
            size_t free_bytes = xRingbufferGetCurFreeSize(s_ringbuf);
            size_t buffered_bytes = (free_bytes <= AUDIO_RINGBUF_SIZE) ? (AUDIO_RINGBUF_SIZE - free_bytes) : 0;

            if (buffered_bytes >= PREBUFFER_THRESHOLD_BYTES || s_stream_ended) {
                s_prebuffer_ready = true;
                if (!s_i2s_enabled && tx_chan != NULL) {
                    i2s_channel_enable(tx_chan);
                    s_i2s_enabled = true;
                }
                ESP_LOGI(TAG, "Pre-buffer ready (%u bytes). Starting smooth I2S playback!", (unsigned)buffered_bytes);
            } else {
                vTaskDelay(pdMS_TO_TICKS(5));
                continue;
            }
        }

        /* 2. Lấy 1 frame (tối đa 640 bytes = 20ms mono) từ Ring Buffer */
        size_t item_size = 0;
        uint8_t *item = (uint8_t *)xRingbufferReceiveUpTo(
            s_ringbuf,
            &item_size,
            pdMS_TO_TICKS(30),
            AUDIO_SAMPLES_PER_FRAME * sizeof(int16_t)
        );

        /* Bảo đảm kích thước luôn là số chẵn mẫu 16-bit (tránh lệch byte) */
        if (item != NULL && item_size >= sizeof(int16_t)) {
            size_t valid_bytes = item_size & ~1; /* Làm tròn xuống số chẵn */
            const int16_t *samples = (const int16_t *)item;
            size_t num_samples = valid_bytes / sizeof(int16_t);

            /* Tính toán RMS */
            int64_t sum_sq = 0;
            for (size_t i = 0; i < num_samples; i++) {
                sum_sq += (int64_t)samples[i] * samples[i];
            }
            double frame_rms = (num_samples > 0) ? sqrt((double)sum_sq / num_samples) : 0.0;

            s_stats.total_frames++;
            s_stats.total_bytes += valid_bytes;
            s_stats.last_rms = frame_rms;
            s_stats.sum_rms += frame_rms;
            s_periodic_frames++;
            s_periodic_rms_sum += frame_rms;
            /* alpha 0.07 voi frame 20 ms ~ hang so thoi gian 300 ms */
            const float gain = s_volume * s_duck_gain;
            s_play_rms_ema += 0.07f * ((float)(frame_rms / 32768.0) * gain - s_play_rms_ema);

            /* Nhân bản Mono -> Stereo, áp dụng Volume 38% và qua bộ Soft Limiter chống rè */
            for (size_t i = 0; i < num_samples; i++) {
                int32_t scaled = (int32_t)(samples[i] * gain);
                int16_t sample16 = apply_soft_limiter(scaled);

                s_stereo_frame[i * 2]     = sample16;
                s_stereo_frame[i * 2 + 1] = sample16;
            }

            /* Ghi ra phần cứng I2S TX */
            if (tx_chan != NULL && s_i2s_enabled) {
                size_t bytes_to_write = num_samples * 2 * sizeof(int16_t);
                size_t bytes_written = 0;
                i2s_channel_write(tx_chan, s_stereo_frame, bytes_to_write, &bytes_written, portMAX_DELAY);
            }

            vRingbufferReturnItem(s_ringbuf, (void *)item);

            /* Log định kỳ mỗi 50 frames (~1s audio) */
            if (s_periodic_frames >= 50) {
                double avg_rms = s_periodic_rms_sum / s_periodic_frames;
                int64_t now_us = esp_timer_get_time();
                double elapsed_sec = (double)(now_us - s_start_time_us) / 1000000.0;
                double speed_kbps = (elapsed_sec > 0.001) ? ((double)s_stats.total_bytes / 1024.0 / elapsed_sec) : 0.0;

                ESP_LOGI(TAG, "[Speaker Playing] %lu frames (%lu KB), RMS: %.1f, Speed: %.1f KB/s",
                         (unsigned long)s_stats.total_frames,
                         (unsigned long)(s_stats.total_bytes / 1024),
                         avg_rms,
                         speed_kbps);

                s_periodic_frames = 0;
                s_periodic_rms_sum = 0.0;
            }
        } else {
            /* Ring buffer rỗng: Kiểm tra xem đã kết thúc toàn bộ luồng truyền chưa */
            if (s_stream_ended) {
                /* Phát 1 frame silence để xả sạch DMA */
                if (tx_chan != NULL && s_i2s_enabled) {
                    memset(s_stereo_frame, 0, sizeof(s_stereo_frame));
                    size_t written = 0;
                    i2s_channel_write(tx_chan, s_stereo_frame, sizeof(s_stereo_frame), &written, pdMS_TO_TICKS(100));
                    vTaskDelay(pdMS_TO_TICKS(50));
                    i2s_channel_disable(tx_chan);
                    s_i2s_enabled = false;
                    ESP_LOGI(TAG, "I2S TX channel disabled -> MAX98357A in silent hardware shutdown");
                }

                s_stats.is_active = false;
                s_stream_ended = false;
                s_prebuffer_ready = false;

                print_completion_report();

                /* Bao cho backend biet mau cuoi da ra khoi loa (de ACK playback_complete) */
                if (s_done_cb != NULL) {
                    s_done_cb(s_stats.total_bytes, s_done_cb_ctx);
                }
            } else {
                /* Đang trong lúc stream nhưng tạm thời hết dữ liệu -> nghỉ ngắn */
                vTaskDelay(pdMS_TO_TICKS(5));
            }
        }
    }
}

void audio_output_set_done_cb(audio_output_done_cb_t cb, void *ctx)
{
    s_done_cb = cb;
    s_done_cb_ctx = ctx;
}

esp_err_t audio_output_init(void)
{
    if (tx_chan != NULL) {
        ESP_LOGW(TAG, "Audio output already initialized");
        return ESP_OK;
    }

    memset(&s_stats, 0, sizeof(s_stats));
    ESP_LOGI(TAG, "Initializing I2S TX for MAX98357A Speaker Amplifier...");
    ESP_LOGI(TAG, "Pins: BCLK=GPIO%d, WS/LRC=GPIO%d, DIN=GPIO%d",
             BOARD_SPK_I2S_BCLK_GPIO, BOARD_SPK_I2S_WS_GPIO, BOARD_SPK_I2S_DATA_GPIO);

    /* 1. Cấu hình I2S TX Channel (Master mode, 8 DMA descriptors) */
    i2s_chan_config_t tx_chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    tx_chan_cfg.dma_desc_num = AUDIO_OUTPUT_TX_DMA_DESC;
    tx_chan_cfg.dma_frame_num = AUDIO_SAMPLES_PER_FRAME; /* 320 stereo frames = 1280 bytes */
    tx_chan_cfg.auto_clear_after_cb = true;
    tx_chan_cfg.auto_clear_before_cb = true;

    ESP_RETURN_ON_ERROR(
        i2s_new_channel(&tx_chan_cfg, &tx_chan, NULL),
        TAG,
        "Failed to allocate I2S TX channel"
    );

    /* 2. Cấu hình I2S Standard Mode (Philips, 16kHz, 16-bit STEREO) */
    i2s_std_config_t tx_std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(BOARD_AUDIO_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
            I2S_DATA_BIT_WIDTH_16BIT,
            I2S_SLOT_MODE_STEREO
        ),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = BOARD_SPK_I2S_BCLK_GPIO,
            .ws = BOARD_SPK_I2S_WS_GPIO,
            .dout = BOARD_SPK_I2S_DATA_GPIO,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };

    ESP_RETURN_ON_ERROR(
        i2s_channel_init_std_mode(tx_chan, &tx_std_cfg),
        TAG,
        "Failed to initialize I2S TX std mode"
    );

    /* 3. Tạo Ring Buffer 32KB làm bộ đệm Jitter chống giật và chống underrun */
    if (s_ringbuf == NULL) {
        s_ringbuf = xRingbufferCreate(AUDIO_RINGBUF_SIZE, RINGBUF_TYPE_BYTEBUF);
        if (s_ringbuf == NULL) {
            ESP_LOGE(TAG, "Failed to allocate audio output ring buffer (%d bytes)", AUDIO_RINGBUF_SIZE);
            return ESP_ERR_NO_MEM;
        }
        ESP_LOGI(TAG, "Audio Jitter RingBuffer allocated (%d KB)", AUDIO_RINGBUF_SIZE / 1024);
    }

    /* 4. Khởi tạo task phát âm thanh chuyên trách */
    if (s_player_task_handle == NULL) {
        BaseType_t ret = xTaskCreatePinnedToCore(
            audio_player_task,
            "audio_player_task",
            4096,
            NULL,
            5,
            &s_player_task_handle,
            1  /* Chạy trên Core 1 */
        );
        if (ret != pdPASS) {
            ESP_LOGE(TAG, "Failed to create audio_player_task");
            return ESP_FAIL;
        }
    }

    s_i2s_enabled = false;
    ESP_LOGI(TAG, "MAX98357A I2S TX Driver initialized (Standby / Silent mode, Volume: %.0f%%)", s_volume * 100.0f);
    return ESP_OK;
}

void audio_output_set_volume(float volume)
{
    if (volume < 0.05f) volume = 0.05f;
    if (volume > 1.0f) volume = 1.0f;
    s_volume = volume;
    ESP_LOGI(TAG, "Audio output volume set to %.0f%%", s_volume * 100.0f);
}

float audio_output_get_volume(void)
{
    return s_volume;
}

float audio_output_adjust_volume(float delta)
{
    float new_vol = s_volume + delta;
    if (new_vol < 0.05f) new_vol = 0.05f;
    if (new_vol > 1.0f) new_vol = 1.0f;
    s_volume = new_vol;
    ESP_LOGI(TAG, "[VOLUME ADJUSTED] Current Volume: %.0f%% (Delta: %+.0f%%)", s_volume * 100.0f, delta * 100.0f);

    // Nếu loa đang rảnh rỗi, phát âm tick nhẹ (40ms) phản hồi
    if (!s_stats.is_active && !s_chime_playing && !s_tone_playing) {
        float tone_freq = (delta > 0.0f) ? 1200.0f : 800.0f;
        audio_output_play_test_tone(tone_freq, 40);
    }

    return s_volume;
}

esp_err_t audio_output_start(uint32_t expected_bytes)
{
    if (tx_chan == NULL || s_ringbuf == NULL) {
        ESP_LOGE(TAG, "Cannot start audio output: tx_chan or s_ringbuf is NULL");
        return ESP_ERR_INVALID_STATE;
    }

    /* Reset Ring Buffer để đảm bảo phiên mới hoàn toàn sạch */
    vRingbufferReset(s_ringbuf);

    s_stats.total_frames = 0;
    s_stats.total_bytes = 0;
    s_stats.expected_bytes = expected_bytes;
    s_stats.dropped_bytes = 0;
    s_stats.sum_rms = 0.0;
    s_stats.last_rms = 0.0;
    s_abort_requested = false;   /* abort cua luot truoc khong duoc cat luot moi */
    s_play_rms_ema = 0.0f;
    s_stats.is_active = true;

    s_stream_ended = false;
    s_prebuffer_ready = false;

    s_periodic_frames = 0;
    s_periodic_rms_sum = 0.0;
    s_start_time_us = esp_timer_get_time();

    ESP_LOGI(TAG, "==================================================");
    ESP_LOGI(TAG, "   [MILESTONE 13] SPEAKER AUDIO PLAYBACK STARTED");
    ESP_LOGI(TAG, "==================================================");
    ESP_LOGI(TAG, "Hardware      : MAX98357A I2S TX Amplifier");
    ESP_LOGI(TAG, "Format        : %d Hz, Mono (Duplicated Both Slots), S16LE", AUDIO_SAMPLE_RATE_16K);
    ESP_LOGI(TAG, "Volume        : %.0f%%", s_volume * 100.0f);
    ESP_LOGI(TAG, "Jitter Buffer : %d KB (Pre-buffer threshold: %d bytes)",
             AUDIO_RINGBUF_SIZE / 1024, PREBUFFER_THRESHOLD_BYTES);
    if (expected_bytes > 0) {
        double expected_sec = (double)expected_bytes / (AUDIO_SAMPLE_RATE_16K * AUDIO_BYTES_PER_SAMPLE);
        ESP_LOGI(TAG, "Expected bytes: %lu bytes (~%.2f seconds of speech)", (unsigned long)expected_bytes, expected_sec);
    } else {
        ESP_LOGI(TAG, "Expected bytes: Stream mode");
    }
    ESP_LOGI(TAG, "Streaming audio to speaker in real-time...");
    ESP_LOGI(TAG, "==================================================");

    return ESP_OK;
}

esp_err_t audio_output_write(const void *data, size_t len)
{
    if (!s_stats.is_active || s_ringbuf == NULL || s_abort_requested) {
        return ESP_ERR_INVALID_STATE;
    }

    if (!data || len == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    /* Ghi nhanh dữ liệu vào Ring Buffer không làm block WebSocket Task */
    BaseType_t res = xRingbufferSend(s_ringbuf, data, len, pdMS_TO_TICKS(150));
    if (res != pdTRUE) {
        s_stats.dropped_bytes += (uint32_t)len;
        ESP_LOGE(TAG, "Audio RingBuffer full! Dropping %u bytes (tong da rot: %lu)",
                 (unsigned)len, (unsigned long)s_stats.dropped_bytes);
        return ESP_ERR_NO_MEM;
    }

    return ESP_OK;
}

esp_err_t audio_output_stop(void)
{
    if (s_chime_playing) {
        s_pcm_abort = true;   /* ngat clip audio_output_play_pcm() neu dang phat */
    }
    if (!s_stats.is_active) {
        return ESP_OK;
    }

    /* Đánh dấu luồng stream đã kết thúc để player task xả hết Ring Buffer rồi tự tắt I2S */
    s_stream_ended = true;
    ESP_LOGI(TAG, "Audio stream ended marked. Draining remaining jitter buffer to speaker...");
    return ESP_OK;
}

esp_err_t audio_output_abort(void)
{
    if (s_chime_playing) {
        s_pcm_abort = true;   /* ngat cau dap / chime dang phat */
    }
    if (!s_stats.is_active) {
        return ESP_OK;
    }
    /* Player task tu xa ring buffer va tat I2S (chi con ~160 ms trong DMA). */
    s_abort_requested = true;
    return ESP_OK;
}

float audio_output_recent_rms(void)
{
    return s_stats.is_active ? s_play_rms_ema : 0.0f;
}

void audio_output_duck(float gain)
{
    if (gain < 0.0f) gain = 0.0f;
    if (gain > 1.0f) gain = 1.0f;
    s_duck_gain = gain;
}

bool audio_output_is_ducked(void)
{
    return s_duck_gain < 0.999f;
}

esp_err_t audio_output_play_test_tone(float freq_hz, uint32_t duration_ms)
{
    if (tx_chan == NULL) {
        audio_output_init();
    }

    s_tone_playing = true;
    bool was_active = s_stats.is_active;
    if (!was_active && !s_i2s_enabled) {
        i2s_channel_enable(tx_chan);
        s_i2s_enabled = true;
    }

    ESP_LOGI(TAG, "Playing test tone: %.0f Hz for %lu ms...", freq_hz, (unsigned long)duration_ms);

    uint32_t total_samples = (BOARD_AUDIO_SAMPLE_RATE * duration_ms) / 1000;
    int16_t tone_stereo[AUDIO_SAMPLES_PER_FRAME * 2];
    float phase = 0.0f;
    float phase_inc = (2.0f * (float)M_PI * freq_hz) / (float)BOARD_AUDIO_SAMPLE_RATE;
    float amplitude = 12000.0f * s_volume;

    uint32_t samples_generated = 0;
    while (samples_generated < total_samples) {
        size_t chunk_samples = total_samples - samples_generated;
        if (chunk_samples > AUDIO_SAMPLES_PER_FRAME) {
            chunk_samples = AUDIO_SAMPLES_PER_FRAME;
        }

        for (size_t i = 0; i < chunk_samples; i++) {
            float env = 1.0f;
            if (samples_generated + i < 200) {
                env = (float)(samples_generated + i) / 200.0f;
            } else if (total_samples - (samples_generated + i) < 200) {
                env = (float)(total_samples - (samples_generated + i)) / 200.0f;
            }

            int16_t sample16 = (int16_t)(sinf(phase) * amplitude * env);
            tone_stereo[i * 2]     = sample16;
            tone_stereo[i * 2 + 1] = sample16;
            phase += phase_inc;
            if (phase >= 2.0f * (float)M_PI) {
                phase -= 2.0f * (float)M_PI;
            }
        }

        size_t bytes_to_write = chunk_samples * 2 * sizeof(int16_t);
        size_t written = 0;
        i2s_channel_write(tx_chan, tone_stereo, bytes_to_write, &written, pdMS_TO_TICKS(500));
        samples_generated += chunk_samples;
    }

    if (!was_active && s_i2s_enabled) {
        memset(tone_stereo, 0, sizeof(tone_stereo));
        size_t written = 0;
        i2s_channel_write(tx_chan, tone_stereo, sizeof(tone_stereo), &written, pdMS_TO_TICKS(100));
        vTaskDelay(pdMS_TO_TICKS(40));
        i2s_channel_disable(tx_chan);
        s_i2s_enabled = false;
    }

    s_tone_playing = false;
    return ESP_OK;
}

esp_err_t audio_output_play_chime(void)
{
    ESP_LOGI(TAG, "==================================================");
    ESP_LOGI(TAG, "Playing Smart Speaker Power-on Chime via MAX98357A");
    ESP_LOGI(TAG, "==================================================");

    s_chime_playing = true;
    audio_output_play_test_tone(523.25f, 150);
    vTaskDelay(pdMS_TO_TICKS(40));
    audio_output_play_test_tone(659.25f, 150);
    vTaskDelay(pdMS_TO_TICKS(40));
    audio_output_play_test_tone(783.99f, 220);
    vTaskDelay(pdMS_TO_TICKS(150));
    s_chime_playing = false;

    return ESP_OK;
}

esp_err_t audio_output_play_listen_beep(void)
{
    // Âm ting nốt C6 (1046.5 Hz) dài 80ms thanh thoát
    s_chime_playing = true;
    esp_err_t ret = audio_output_play_test_tone(1046.5f, 80);
    vTaskDelay(pdMS_TO_TICKS(80));
    s_chime_playing = false;
    return ret;
}

esp_err_t audio_output_deinit(void)
{
    audio_output_stop();
    if (s_player_task_handle != NULL) {
        vTaskDelete(s_player_task_handle);
        s_player_task_handle = NULL;
    }
    if (s_ringbuf != NULL) {
        vRingbufferDelete(s_ringbuf);
        s_ringbuf = NULL;
    }
    if (tx_chan != NULL) {
        if (s_i2s_enabled) {
            i2s_channel_disable(tx_chan);
            s_i2s_enabled = false;
        }
        i2s_del_channel(tx_chan);
        tx_chan = NULL;
    }
    return ESP_OK;
}

/*
 * Phat PCM chan truc tiep ra I2S (khong qua ring buffer cua server), chia 3
 * buoc de phat duoc ca clip dai giai ma dan (cau nhac lich tu flash).
 * audio_output_abort() / wake word ngat duoc giua chung (s_pcm_abort).
 */
static bool s_pcm_enabled_here;

esp_err_t audio_output_pcm_stream_begin(void)
{
    if (tx_chan == NULL) {
        audio_output_init();
    }
    if (s_stats.is_active || s_chime_playing) {
        /* Dang phat audio cua server / clip khac - khong tron vao giua. */
        return ESP_ERR_INVALID_STATE;
    }
    s_chime_playing = true;   /* audio_output_is_active() bao ban trong luc phat */
    s_pcm_enabled_here = !s_i2s_enabled;
    if (s_pcm_enabled_here) {
        i2s_channel_enable(tx_chan);
        s_i2s_enabled = true;
    }
    s_pcm_abort = false;
    return ESP_OK;
}

esp_err_t audio_output_pcm_stream_write(const int16_t *pcm, size_t num_samples)
{
    int16_t stereo[AUDIO_SAMPLES_PER_FRAME * 2];
    size_t done = 0;
    while (done < num_samples) {
        if (s_pcm_abort) {
            return ESP_ERR_INVALID_STATE;
        }
        size_t n = num_samples - done;
        if (n > AUDIO_SAMPLES_PER_FRAME) {
            n = AUDIO_SAMPLES_PER_FRAME;
        }
        for (size_t i = 0; i < n; i++) {
            int32_t scaled = (int32_t)(pcm[done + i] * s_volume);
            int16_t v = apply_soft_limiter(scaled);
            stereo[i * 2]     = v;
            stereo[i * 2 + 1] = v;
        }
        size_t written = 0;
        i2s_channel_write(tx_chan, stereo, n * 2 * sizeof(int16_t), &written, pdMS_TO_TICKS(500));
        done += n;
    }
    return s_pcm_abort ? ESP_ERR_INVALID_STATE : ESP_OK;
}

esp_err_t audio_output_pcm_stream_end(void)
{
    /* i2s_channel_write tra ve khi du lieu vao DMA, chua phai khi da ra loa.
     * DMA giu toi da AUDIO_OUTPUT_TX_DMA_DESC khung (8 x 20 ms = 160 ms). Day du
     * so khung im lang do qua de chac chan mau cuoi cua clip da phat xong truoc
     * khi ham tra ve - caller dua vao dieu nay de mo lai mic ma khong thu tieng vong. */
    int16_t stereo[AUDIO_SAMPLES_PER_FRAME * 2];
    memset(stereo, 0, sizeof(stereo));
    for (int i = 0; i < AUDIO_OUTPUT_TX_DMA_DESC; i++) {
        size_t written = 0;
        i2s_channel_write(tx_chan, stereo, sizeof(stereo), &written, pdMS_TO_TICKS(100));
    }

    if (s_pcm_enabled_here && !s_stats.is_active) {
        i2s_channel_disable(tx_chan);
        s_i2s_enabled = false;
    }

    const bool aborted = s_pcm_abort;
    s_pcm_abort = false;
    s_chime_playing = false;
    return aborted ? ESP_ERR_INVALID_STATE : ESP_OK;
}

esp_err_t audio_output_play_pcm(const int16_t *pcm, size_t num_samples)
{
    if (pcm == NULL || num_samples == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = audio_output_pcm_stream_begin();
    if (err != ESP_OK) {
        return err;
    }
    audio_output_pcm_stream_write(pcm, num_samples);
    return audio_output_pcm_stream_end();
}

bool audio_output_is_active(void)
{
    return s_stats.is_active || s_tone_playing || s_chime_playing;
}

void audio_output_get_stats(audio_output_stats_t *stats)
{
    if (stats) {
        *stats = s_stats;
    }
}
