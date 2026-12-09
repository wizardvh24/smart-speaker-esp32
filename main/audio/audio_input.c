#include "audio_input.h"
#include "board_pins.h"

#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "esp_check.h"
#include "driver/i2s_std.h"

static const char *TAG = "AUDIO_IN";

static i2s_chan_handle_t rx_chan = NULL;
static bool is_running = false;

/*
 * Cấu hình hệ số khuếch đại phần mềm (Software Gain).
 * Mức x6.5 (+16.3 dB) kết hợp Soft Limiter:
 * Giúp đưa biên độ tiếng nói thường ngày tiệm cận với tập huấn luyện TinyML (~0.12-0.18 RMS),
 * trong khi Soft Limiter giữ cho đỉnh sóng không bị vỡ/bẹp khi nói sát mic.
 */
#define MIC_DIGITAL_GAIN_MULTIPLIER 6.5f

/* Gain dang dung. Ha thap khi loa dang phat (tieng loa lot vao mic se cham bo
 * gioi han va bi cat dinh, lam meo ca giong nguoi) - xem audio_input_set_gain(). */
static volatile float s_mic_gain = MIC_DIGITAL_GAIN_MULTIPLIER;

/*
 * Bộ lọc thông cao IIR 1st-order (High-Pass Filter, fc ≈ 80 Hz, fs = 16000 Hz).
 * Hệ số alpha = RC / (RC + dt) ≈ 0.9695f.
 * Triệt tiêu tiếng thở, gió, tiếng bịch rịt và DC drift của MEMS INMP441.
 */
static float s_hpf_y_prev = 0.0f;
static float s_hpf_x_prev = 0.0f;

/*
 * Bộ đệm đọc mẫu thô mono 32-bit I2S từ INMP441.
 * Với chế độ Hardware Mono Left: Mỗi frame 20ms cần đúng 320 mẫu 32-bit (1280 bytes).
 * Không dùng Stereo giả lập -> Triệt tiêu 100% nguy cơ trượt pha chẵn lẻ gây mất tiếng!
 */
static int32_t raw_i2s_mono_buf[AUDIO_SAMPLES_PER_FRAME];

static inline int16_t mic_soft_limiter(int32_t sample)
{
    const int32_t THRESHOLD = 24000;
    const int32_t LIMIT = 32000;

    if (sample > THRESHOLD) {
        int32_t excess = sample - THRESHOLD;
        sample = THRESHOLD + (excess * (LIMIT - THRESHOLD)) / (excess + (LIMIT - THRESHOLD));
    } else if (sample < -THRESHOLD) {
        int32_t excess = -sample - THRESHOLD;
        sample = -(THRESHOLD + (excess * (LIMIT - THRESHOLD)) / (excess + (LIMIT - THRESHOLD)));
    }
    return (int16_t)sample;
}

esp_err_t audio_input_init(void)
{
    if (rx_chan != NULL) {
        ESP_LOGW(TAG, "Audio input already initialized");
        return ESP_OK;
    }

    ESP_LOGI(TAG, "Initializing I2S RX for INMP441...");

    /* 1. Cấu hình I2S RX channel với 16 DMA descriptors (320ms đệm chống rớt gói khi mạng bận) */
    i2s_chan_config_t rx_chan_cfg =
        I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    rx_chan_cfg.dma_desc_num = 16;
    rx_chan_cfg.dma_frame_num = AUDIO_SAMPLES_PER_FRAME; /* 320 mẫu mono = 1280 bytes/desc */
    rx_chan_cfg.auto_clear_after_cb = false;
    rx_chan_cfg.auto_clear_before_cb = false;

    ESP_RETURN_ON_ERROR(
        i2s_new_channel(&rx_chan_cfg, NULL, &rx_chan),
        TAG,
        "Failed to allocate I2S channel"
    );

    /*
     * 2. Cấu hình I2S Standard (Philips mode, 16kHz, 32-bit slot, Hardware MONO LEFT).
     * INMP441 chân L/R nối GND -> truyền ở kênh Trái (Left: WS = LOW).
     * Bằng cách cấu hình MONO với slot_mask = I2S_STD_SLOT_LEFT:
     * - Phần cứng I2S tự động CHỈ lấy mẫu khi WS = LOW.
     * - Mỗi mẫu đọc được từ DMA 100% luôn là dữ liệu mic hợp lệ.
     * - Không bị kênh Phải (tri-state/nhiễu rác) xen vào, không lo lệch pha hay mất tiếng!
     */
    i2s_std_slot_config_t slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
        I2S_DATA_BIT_WIDTH_32BIT,
        I2S_SLOT_MODE_MONO
    );
    slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;

    i2s_std_config_t rx_std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(BOARD_AUDIO_SAMPLE_RATE),
        .slot_cfg = slot_cfg,
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = BOARD_MIC_I2S_BCLK_GPIO,
            .ws = BOARD_MIC_I2S_WS_GPIO,
            .dout = I2S_GPIO_UNUSED,
            .din = BOARD_MIC_I2S_DATA_GPIO,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };

    ESP_RETURN_ON_ERROR(
        i2s_channel_init_std_mode(rx_chan, &rx_std_cfg),
        TAG,
        "Failed to initialize I2S standard mode"
    );

    ESP_LOGI(TAG, "Audio input initialized (16kHz Hardware Mono Left, 16 DMA Descs, Gain=%.1fx)",
             MIC_DIGITAL_GAIN_MULTIPLIER);

    return ESP_OK;
}

esp_err_t audio_input_start(void)
{
    if (rx_chan == NULL) {
        ESP_LOGE(TAG, "Audio input not initialized");
        return ESP_ERR_INVALID_STATE;
    }

    if (is_running) {
        return ESP_OK;
    }

    ESP_RETURN_ON_ERROR(
        i2s_channel_enable(rx_chan),
        TAG,
        "Failed to enable I2S channel"
    );

    /* 
     * Đọc xả 6 frame đầu (~120ms) để loại bỏ hoàn toàn tiếng bụp (transient pop / DC jump)
     * sinh ra khi bật xung clock I2S và cảm biến MEMS INMP441 nạp nguồn ổn định.
     */
    size_t dummy_bytes = 0;
    for (int i = 0; i < 6; i++) {
        i2s_channel_read(rx_chan, raw_i2s_mono_buf, sizeof(raw_i2s_mono_buf), &dummy_bytes, pdMS_TO_TICKS(50));
    }

    /* Reset trạng thái bộ lọc thông cao sau khi xả các frame nhiễu khởi động */
    s_hpf_y_prev = 0.0f;
    s_hpf_x_prev = 0.0f;

    is_running = true;
    ESP_LOGI(TAG, "Audio input started (flushed startup transient, HPF 80Hz + Soft Limiter enabled)");
    return ESP_OK;
}

esp_err_t audio_input_read(int16_t *dest, size_t samples_count, size_t *samples_read, TickType_t ticks_to_wait)
{
    if (rx_chan == NULL || !is_running || dest == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    size_t count_to_read = samples_count;
    if (count_to_read > AUDIO_SAMPLES_PER_FRAME) {
        count_to_read = AUDIO_SAMPLES_PER_FRAME;
    }

    /* Đọc trực tiếp các mẫu mono 32-bit: 320 * 4 = 1280 bytes */
    size_t bytes_to_read = count_to_read * sizeof(int32_t);
    size_t bytes_read = 0;

    uint32_t timeout_ms = (ticks_to_wait == portMAX_DELAY) ? 1000 : (uint32_t)(ticks_to_wait * portTICK_PERIOD_MS);
    if (timeout_ms < 1000) {
        timeout_ms = 1000;
    }

    esp_err_t ret = i2s_channel_read(
        rx_chan,
        raw_i2s_mono_buf,
        bytes_to_read,
        &bytes_read,
        timeout_ms
    );

    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "i2s_channel_read error: %s (%d)", esp_err_to_name(ret), ret);
        return ret;
    }

    size_t num_samples = bytes_read / sizeof(int32_t);

    /*
     * Xử lý tín hiệu:
     * 1. Lấy 16-bit cao (>> 16) từ slot 32-bit (INMP441 MSB-aligned).
     * 2. Lọc thông cao IIR 80 Hz triệt tiêu tiếng thở và DC offset.
     * 3. Nhân gain nhẹ nhàng (3.2x) và qua Soft Limiter chống bẹp đỉnh sóng.
     */
    for (size_t i = 0; i < num_samples; i++) {
        int32_t raw_sample = raw_i2s_mono_buf[i] >> 16;

        /* High-pass filter 80Hz */
        float x_in = (float)raw_sample;
        float y_out = 0.9695f * (s_hpf_y_prev + x_in - s_hpf_x_prev);
        s_hpf_x_prev = x_in;
        s_hpf_y_prev = y_out;

        /* Gain 3.2x và Soft Limiter */
        int32_t amplified = (int32_t)(y_out * s_mic_gain);
        dest[i] = mic_soft_limiter(amplified);
    }

    if (samples_read != NULL) {
        *samples_read = num_samples;
    }

    return ESP_OK;
}

esp_err_t audio_input_stop(void)
{
    if (rx_chan == NULL || !is_running) {
        return ESP_OK;
    }

    ESP_RETURN_ON_ERROR(
        i2s_channel_disable(rx_chan),
        TAG,
        "Failed to disable I2S channel"
    );

    is_running = false;
    ESP_LOGI(TAG, "Audio input stopped");
    return ESP_OK;
}

esp_err_t audio_input_deinit(void)
{
    if (rx_chan == NULL) {
        return ESP_OK;
    }

    if (is_running) {
        audio_input_stop();
    }

    ESP_RETURN_ON_ERROR(
        i2s_del_channel(rx_chan),
        TAG,
        "Failed to delete I2S channel"
    );

    rx_chan = NULL;
    ESP_LOGI(TAG, "Audio input deinitialized");
    return ESP_OK;
}

void audio_input_set_gain(float gain)
{
    if (gain < 0.5f) gain = 0.5f;
    if (gain > 16.0f) gain = 16.0f;
    s_mic_gain = gain;
}

float audio_input_get_gain(void)
{
    return s_mic_gain;
}

float audio_input_default_gain(void)
{
    return MIC_DIGITAL_GAIN_MULTIPLIER;
}
