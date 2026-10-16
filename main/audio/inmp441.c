#include "inmp441.h"

#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <inttypes.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_check.h"

static const char *TAG = "INMP441";

/* Handle cho I2S RX channel */
static i2s_chan_handle_t rx_chan = NULL;

/* Task handle */
static TaskHandle_t mic_task_handle = NULL;

i2s_chan_handle_t inmp441_get_rx_channel(void)
{
    return rx_chan;
}

esp_err_t inmp441_init(void)
{
    /* Cấu hình kênh RX (Master mode) */
    i2s_chan_config_t rx_chan_cfg =
        I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);

    ESP_RETURN_ON_ERROR(
        i2s_new_channel(&rx_chan_cfg, NULL, &rx_chan),
        TAG,
        "Failed to allocate I2S channel"
    );

    /* Cấu hình chế độ I2S Standard (Philips mode) */
    i2s_std_config_t rx_std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
            I2S_SLOT_BITS,
            I2S_SLOT_MODE_MONO
        ),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = MIC_I2S_BCLK_GPIO,
            .ws = MIC_I2S_WS_GPIO,
            .dout = I2S_GPIO_UNUSED,
            .din = MIC_I2S_DATA_GPIO,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };

    /* Khởi tạo kênh RX */
    ESP_RETURN_ON_ERROR(
        i2s_channel_init_std_mode(rx_chan, &rx_std_cfg),
        TAG,
        "Failed to initialize I2S standard mode"
    );

    /* Bật kênh RX */
    ESP_RETURN_ON_ERROR(
        i2s_channel_enable(rx_chan),
        TAG,
        "Failed to enable I2S channel"
    );

    printf("\n");
    printf("========================================\n");
    printf("INMP441 I2S microphone initialized\n");
    printf("BCLK : GPIO%d\n", MIC_I2S_BCLK_GPIO);
    printf("WS   : GPIO%d\n", MIC_I2S_WS_GPIO);
    printf("DATA : GPIO%d\n", MIC_I2S_DATA_GPIO);
    printf("Rate : %d Hz\n", AUDIO_SAMPLE_RATE);
    printf("Slot : 32-bit\n");
    printf("Mode : LEFT / MONO\n");
    printf("========================================\n");
    printf("\n");

    return ESP_OK;
}

static void microphone_task(void *args)
{
    /* Bộ đệm đọc mẫu âm thanh: 512 mẫu 32-bit (2048 bytes) */
    int32_t *samples = calloc(AUDIO_BUFFER_SAMPLES, sizeof(int32_t));
    if (samples == NULL) {
        ESP_LOGE(TAG, "Failed to allocate memory for audio samples");
        vTaskDelete(NULL);
        return;
    }

    size_t bytes_read = 0;
    uint32_t print_counter = 0;

    ESP_LOGI(TAG, "Microphone task is running...");

    while (1) {
        /* Đọc dữ liệu từ mic qua I2S */
        esp_err_t ret = i2s_channel_read(
            rx_chan,
            samples,
            AUDIO_BUFFER_SAMPLES * sizeof(int32_t),
            &bytes_read,
            portMAX_DELAY
        );

        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "I2S read failed: %s", esp_err_to_name(ret));
            continue;
        }

        int samples_read = bytes_read / sizeof(int32_t);
        if (samples_read <= 0) {
            continue;
        }

        /*
         * Tính RMS và Peak:
         * INMP441 xuất âm thanh 24-bit trong slot 32-bit.
         * Lấy 16-bit cao (>> 16) để có dạng signed 16-bit PCM.
         */
        int64_t sum_squares = 0;
        int32_t peak = 0;

        for (int i = 0; i < samples_read; i++) {
            int32_t sample = samples[i] >> 16;
            int32_t abs_sample = (sample < 0) ? -sample : sample;

            if (abs_sample > peak) {
                peak = abs_sample;
            }

            sum_squares += (int64_t)sample * sample;
        }

        double rms = sqrt((double)sum_squares / samples_read);

        /* In ra màn hình ~ 4 lần/giây để tránh nghẽn UART */
        if (++print_counter >= 4) {
            print_counter = 0;
            printf(
                "Audio: samples=%d rms=%.1f peak=%" PRId32 " first=%" PRId32 "\n",
                samples_read,
                rms,
                peak,
                samples[0] >> 16
            );
        }
    }

    free(samples);
    vTaskDelete(NULL);
}

esp_err_t inmp441_start_task(void)
{
    if (rx_chan == NULL) {
        ESP_LOGE(TAG, "I2S rx channel is not initialized! Call inmp441_init() first.");
        return ESP_ERR_INVALID_STATE;
    }

    BaseType_t res = xTaskCreate(
        microphone_task,
        "mic_task",
        4096,
        NULL,
        5,
        &mic_task_handle
    );

    return (res == pdPASS) ? ESP_OK : ESP_FAIL;
}
