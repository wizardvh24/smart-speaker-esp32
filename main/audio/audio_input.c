#include "audio_input.h"
#include "board_pins.h"

#include <math.h>
#include "esp_log.h"
#include "esp_check.h"
#include "driver/i2s_std.h"
#include "driver/gpio.h"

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
static float s_hpf_y_prev[AUDIO_INPUT_CHANNELS];
static float s_hpf_x_prev[AUDIO_INPUT_CHANNELS];

/*
 * Bộ đệm đọc mẫu thô, 16 bit xen kẽ trái/phải (mic 1, mic 2, mic 1, ...).
 * INMP441 phát 24 bit trong khe 32 bit; phần cứng I2S chỉ giữ 16 bit cao nên 2 mic
 * tốn đúng bằng RAM của 1 mic đọc 32 bit. Luôn đọc trọn khung = trọn DMA buffer,
 * nên thứ tự trái/phải không thể bị lệch.
 */
static int16_t s_raw[AUDIO_SAMPLES_PER_FRAME][AUDIO_INPUT_CHANNELS];
#if AUDIO_INPUT_CHANNELS == 1
/* 1 mic: doc y nhu ban cu - mono 32 bit, lay 16 bit cao bang phan mem. */
static int32_t s_raw32[AUDIO_SAMPLES_PER_FRAME];
#define I2S_DMA_DESC_NUM 16
#else
#define I2S_DMA_DESC_NUM 10
#endif

/*
 * Theo dõi tín hiệu thô (trước lọc và gain) của từng mic. Mic thật luôn có nhiễu nền
 * vài LSB; chân không ai lái (điện trở kéo xuống nội) cho ra hằng số.
 *
 * Dây lỏng thì chập chờn giữa hằng số và nhiễu kịch thang, mà nhiễu đó đã từng làm
 * KWS chấm > 0.9. Nên chỉ một khung hằng số là coi như mất mic ngay, và phải có tín
 * hiệu liên tục MIC_STABLE_FRAMES mới tin lại.
 */
#define LEVEL_WIN_FRAMES    50   /* 1 s */
#define LEVEL_LOG_WINS      10   /* 10 s */
#define MIC_FRAME_MIN_P2P   2
#define MIC_STABLE_FRAMES   250  /* 5 s */
typedef struct {
    int16_t min, max;
    int64_t sum, sum_sq;
    uint32_t good_frames;   /* số khung liên tiếp có tín hiệu */
    uint32_t dropouts;      /* số lần mất tín hiệu từ lần log trước */
    volatile bool alive;
} mic_level_t;
static mic_level_t s_level[AUDIO_INPUT_CHANNELS];
static uint32_t s_level_frames, s_level_wins;

static void level_restart(void)
{
    for (int m = 0; m < AUDIO_INPUT_CHANNELS; m++) {
        s_level[m].min = INT16_MAX;
        s_level[m].max = INT16_MIN;
        s_level[m].sum = 0;
        s_level[m].sum_sq = 0;
    }
    s_level_frames = 0;
}

static void level_update(void)
{
    for (int m = 0; m < AUDIO_INPUT_CHANNELS; m++) {
        mic_level_t *l = &s_level[m];
        int lo = INT16_MAX, hi = INT16_MIN;
        for (int i = 0; i < AUDIO_SAMPLES_PER_FRAME; i++) {
            const int32_t v = s_raw[i][m];
            if (v < lo) lo = v;
            if (v > hi) hi = v;
            l->sum += v;
            l->sum_sq += v * v;
        }
        if (lo < l->min) l->min = (int16_t)lo;
        if (hi > l->max) l->max = (int16_t)hi;

        if (hi - lo < MIC_FRAME_MIN_P2P) {
            if (l->good_frames > 0) l->dropouts++;
            l->good_frames = 0;
            if (l->alive) {
                l->alive = false;
                ESP_LOGW(TAG, "[MIC%d] MAT TIN HIEU (long day VDD/GND/SCK/WS/SD?) - bo qua mic nay", m + 1);
            }
        } else if (++l->good_frames == MIC_STABLE_FRAMES) {
            l->alive = true;
            ESP_LOGI(TAG, "[MIC%d] tin hieu on dinh - bat dau dung", m + 1);
        }
    }
    if (++s_level_frames < LEVEL_WIN_FRAMES) {
        return;
    }

    const bool periodic = (s_level_wins++ % LEVEL_LOG_WINS == 0);
    for (int m = 0; m < AUDIO_INPUT_CHANNELS; m++) {
        mic_level_t *l = &s_level[m];
        const float n = (float)(LEVEL_WIN_FRAMES * AUDIO_SAMPLES_PER_FRAME);
        const float mean = (float)l->sum / n;
        const float var = (float)l->sum_sq / n - mean * mean;
        const int p2p = l->max - l->min;
        if (periodic) {
            ESP_LOGI(TAG, "[MIC%d] %s: muc tho 1 s rms=%.1f dinh-dinh=%d dc=%.0f, chap chon %lu lan", m + 1,
                     l->alive ? "OK" : l->dropouts ? "CHAP CHON" : l->good_frames ? "dang kiem tra" : "IM LANG",
                     sqrtf(var > 0.0f ? var : 0.0f), p2p, mean, (unsigned long)l->dropouts);
            l->dropouts = 0;
        }
    }
    level_restart();
}

bool audio_input_mic_alive(int mic)
{
    return mic >= 0 && mic < AUDIO_INPUT_CHANNELS && s_level[mic].alive;
}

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

#if CONFIG_MIC2_ENABLE
    /* Chọn kênh phải cho mic 2 TRƯỚC khi có xung clock, để hai mic không cùng lái SD. */
    ESP_RETURN_ON_ERROR(gpio_set_level(BOARD_MIC2_LR_GPIO, 1), TAG, "MIC2 L/R level");
    const gpio_config_t lr_cfg = {
        .pin_bit_mask = 1ULL << BOARD_MIC2_LR_GPIO,
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&lr_cfg), TAG, "MIC2 L/R gpio");
#endif

    /* 1. DMA: 2 mic 10 desc (200 ms), 1 mic 16 desc (320 ms) như bản cũ */
    i2s_chan_config_t rx_chan_cfg =
        I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    rx_chan_cfg.dma_desc_num = I2S_DMA_DESC_NUM;
    rx_chan_cfg.dma_frame_num = AUDIO_SAMPLES_PER_FRAME; /* 20 ms; 2 mic = 1280 byte/desc */
    rx_chan_cfg.auto_clear_after_cb = false;
    rx_chan_cfg.auto_clear_before_cb = false;

    ESP_RETURN_ON_ERROR(
        i2s_new_channel(&rx_chan_cfg, NULL, &rx_chan),
        TAG,
        "Failed to allocate I2S channel"
    );

    /*
     * 2. I2S Philips 16 kHz: INMP441 cần khe 32 bit, chỉ giữ 16 bit cao.
     * Mic 1 (L/R = GND) phát khi WS = 0 (trái), mic 2 (L/R = 1) phát khi WS = 1 (phải);
     * mỗi mic tự nhả SD ngoài khe của mình nên nối chung một chân data được.
     */
#if AUDIO_INPUT_CHANNELS == 2
    i2s_std_slot_config_t slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
        I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;
    slot_cfg.ws_width = 32;
    slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;
#else
    i2s_std_slot_config_t slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
        I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO);
    slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;
#endif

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

#if AUDIO_INPUT_CHANNELS == 2
    /* Khe của mic không gắn phải về 0 thay vì trôi nổi (để nhận ra mic im lặng). */
    gpio_set_pull_mode(BOARD_MIC_I2S_DATA_GPIO, GPIO_PULLDOWN_ONLY);
#endif

    ESP_LOGI(TAG, "Audio input initialized (16 kHz, %d mic, %d DMA desc, gain=%.1fx)",
             AUDIO_INPUT_CHANNELS, I2S_DMA_DESC_NUM, MIC_DIGITAL_GAIN_MULTIPLIER);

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
#if AUDIO_INPUT_CHANNELS == 1
        i2s_channel_read(rx_chan, s_raw32, sizeof(s_raw32), &dummy_bytes, 50);
#else
        i2s_channel_read(rx_chan, s_raw, sizeof(s_raw), &dummy_bytes, 50);
#endif
    }

    /* Reset trạng thái bộ lọc thông cao sau khi xả các frame nhiễu khởi động */
    for (int m = 0; m < AUDIO_INPUT_CHANNELS; m++) {
        s_hpf_y_prev[m] = 0.0f;
        s_hpf_x_prev[m] = 0.0f;
    }
    level_restart();

    is_running = true;
    ESP_LOGI(TAG, "Audio input started (flushed startup transient, HPF 80Hz + Soft Limiter enabled)");
    return ESP_OK;
}

esp_err_t audio_input_read(int16_t dest[AUDIO_INPUT_CHANNELS][AUDIO_SAMPLES_PER_FRAME])
{
    if (rx_chan == NULL || !is_running || dest == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    size_t bytes_read = 0;
#if AUDIO_INPUT_CHANNELS == 1
    void *const rd_buf = s_raw32;
    const size_t rd_len = sizeof(s_raw32);
#else
    void *const rd_buf = s_raw;
    const size_t rd_len = sizeof(s_raw);
#endif
    esp_err_t ret = i2s_channel_read(rx_chan, rd_buf, rd_len, &bytes_read, 1000);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "i2s_channel_read error: %s (%d)", esp_err_to_name(ret), ret);
        return ret;
    }
    if (bytes_read != rd_len) {
        return ESP_ERR_INVALID_SIZE;
    }
#if AUDIO_INPUT_CHANNELS == 1
    for (int i = 0; i < AUDIO_SAMPLES_PER_FRAME; i++) {
        s_raw[i][0] = (int16_t)(s_raw32[i] >> 16);
    }
#endif

    level_update();

    /* Từng mic: lọc thông cao 80 Hz (tiếng thở, DC) -> gain -> soft limiter. */
    for (int m = 0; m < AUDIO_INPUT_CHANNELS; m++) {
        for (int i = 0; i < AUDIO_SAMPLES_PER_FRAME; i++) {
            const float x_in = (float)s_raw[i][m];
            const float y_out = 0.9695f * (s_hpf_y_prev[m] + x_in - s_hpf_x_prev[m]);
            s_hpf_x_prev[m] = x_in;
            s_hpf_y_prev[m] = y_out;
            dest[m][i] = mic_soft_limiter((int32_t)(y_out * s_mic_gain));
        }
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
