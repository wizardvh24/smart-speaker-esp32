/*
 * Test PSRAM toi thieu. Neu firmware nay boot toi app_main va in
 * "KET QUA: PSRAM OK" thi PSRAM tren board dung duoc; loi treo truoc day
 * nam o cau hinh project smart-speaker, khong phai phan cung.
 */
#include <stdio.h>
#include <stdint.h>
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_psram.h"
#include "esp_timer.h"

static const char *TAG = "psram_test";

void app_main(void)
{
    ESP_LOGI(TAG, "Da toi app_main. PSRAM khoi tao: %s, kich thuoc: %u KB",
             esp_psram_is_initialized() ? "co" : "KHONG",
             (unsigned)(esp_psram_get_size() / 1024));
    ESP_LOGI(TAG, "Heap PSRAM trong: %u KB, SRAM noi trong: %u KB",
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));

    const size_t n = 1024 * 1024 / sizeof(uint32_t);   /* 1 MB */
    uint32_t *buf = heap_caps_malloc(n * sizeof(uint32_t), MALLOC_CAP_SPIRAM);
    if (buf == NULL) {
        ESP_LOGE(TAG, "KET QUA: khong cap phat duoc 1 MB tren PSRAM");
        return;
    }

    const int64_t t0 = esp_timer_get_time();
    for (size_t i = 0; i < n; i++) {
        buf[i] = (uint32_t)i * 2654435761u;
    }
    size_t bad = 0;
    for (size_t i = 0; i < n; i++) {
        if (buf[i] != (uint32_t)i * 2654435761u) {
            bad++;
        }
    }
    const int64_t us = esp_timer_get_time() - t0;
    heap_caps_free(buf);

    if (bad == 0) {
        ESP_LOGI(TAG, "KET QUA: PSRAM OK - ghi + doc 1 MB trong %lld ms", (long long)(us / 1000));
    } else {
        ESP_LOGE(TAG, "KET QUA: PSRAM LOI - %u/%u word sai", (unsigned)bad, (unsigned)n);
    }
}
