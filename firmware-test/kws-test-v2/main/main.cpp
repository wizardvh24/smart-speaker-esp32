#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "vika_kws_v2.h"
#include "test_audio_samples.h"

static const char *TAG = "KWS_TEST_V2";

// 100 KB la nguong toi thieu vika_v2_init() chap nhan; dung 128 KB de co bien
// an toan va khop voi CONFIG_VIKA_V2_ARENA_KB cua firmware chinh.
#define TENSOR_ARENA_SIZE  (128 * 1024)
static uint8_t s_tensor_arena[TENSOR_ARENA_SIZE] __attribute__((aligned(16)));

static bool run_sample_stream(const int16_t *samples, size_t total_samples, const char *name, bool expect_detect, vika_v2_result_t *final_res) {
    ESP_LOGI(TAG, "\n--- Feeding Sample Stream: %s (%u samples = %u frames) ---",
             name, (unsigned int)total_samples, (unsigned int)(total_samples / VIKA_V2_HOP_SAMPLES));
    
    bool detected = false;
    float max_score = 0.0f;
    int64_t sum_nn_time = 0;
    int64_t sum_dsp_time = 0;
    int nn_count = 0;

    vika_v2_result_t res;
    size_t num_frames = total_samples / VIKA_V2_HOP_SAMPLES;

    for (size_t f = 0; f < num_frames; f++) {
        const int16_t *hop = &samples[f * VIKA_V2_HOP_SAMPLES];
        vika_v2_status_t st = vika_v2_process_frame(hop, &res);

        if (res.score > max_score) {
            max_score = res.score;
        }
        if (res.vad_active) {
            sum_dsp_time += res.dsp_time_us;
            sum_nn_time += res.nn_time_us;
            nn_count++;
        }

        if (st == VIKA_V2_DETECTED) {
            detected = true;
            ESP_LOGI(TAG, "  >>> WAKE DETECTED at frame %u! Score: %.4f, Total Time: %.2f ms",
                     (unsigned int)f, res.score, res.total_time_us / 1000.0f);
        }
    }

    if (final_res != nullptr) {
        *final_res = res;
    }

    float avg_dsp_ms = (nn_count > 0) ? (float)(sum_dsp_time / nn_count) / 1000.0f : 0.0f;
    float avg_nn_ms  = (nn_count > 0) ? (float)(sum_nn_time / nn_count) / 1000.0f : 0.0f;

    ESP_LOGI(TAG, "Stream Summary for %s:", name);
    ESP_LOGI(TAG, "  Detected:    %s (Expected: %s)", detected ? "YES" : "NO", expect_detect ? "YES" : "NO");
    ESP_LOGI(TAG, "  Max Score:   %.4f", max_score);
    ESP_LOGI(TAG, "  VAD Active:  %d / %u frames", nn_count, (unsigned int)num_frames);
    ESP_LOGI(TAG, "  Avg DSP:     %.2f ms / frame", avg_dsp_ms);
    ESP_LOGI(TAG, "  Avg NN:      %.2f ms / frame (Budget: 20.0 ms)", avg_nn_ms);

    bool pass = (detected == expect_detect);
    ESP_LOGI(TAG, "  Test Result: %s", pass ? "[PASS]" : "[FAIL]");
    return pass;
}

extern "C" void app_main(void) {
    ESP_LOGI(TAG, "==================================================================");
    ESP_LOGI(TAG, "  VIKA KWS V2 — STANDALONE VERIFICATION TEST (TFLITE MICRO)");
    ESP_LOGI(TAG, "==================================================================");

    size_t free_sram_start = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    ESP_LOGI(TAG, "Hardware Diagnostic:");
    ESP_LOGI(TAG, "  Target Architecture: ESP32-S3 Dual-Core 240MHz");
    ESP_LOGI(TAG, "  Free Internal SRAM:  %u bytes (%.2f KB)",
             (unsigned int)free_sram_start, free_sram_start / 1024.0f);

    // 1. Khởi tạo KWS v2 Adapter
    vika_v2_config_t cfg = {
        .threshold = 0.55f,
        .patience = 2,
        .cooldown_frames = 15,
        .vad_threshold = 0.008f,
        .tensor_arena = s_tensor_arena,
        .tensor_arena_size = sizeof(s_tensor_arena),
    };

    int64_t t0 = esp_timer_get_time();
    esp_err_t err = vika_v2_init(&cfg);
    int64_t init_time_us = esp_timer_get_time() - t0;

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "[-] FATAL: vika_v2_init() FAILED with code %d", err);
        return;
    }
    ESP_LOGI(TAG, "[+] vika_v2_init() SUCCEEDED in %.2f ms", init_time_us / 1000.0f);

    size_t free_sram_after = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    ESP_LOGI(TAG, "  Free Internal SRAM after init: %u bytes (%.2f KB)",
             (unsigned int)free_sram_after, free_sram_after / 1024.0f);

    bool all_passed = true;
    vika_v2_result_t res;

    // Test Case 1: Silence
    vika_v2_reset();
    bool tc1 = run_sample_stream(g_test_silence_sample, KWS_TEST_SAMPLE_COUNT, "TC1_SILENCE", false, &res);
    if (!tc1) all_passed = false;

    // Test Case 2: Negative Confuser
    vika_v2_reset();
    bool tc2 = run_sample_stream(g_test_negative_sample, KWS_TEST_SAMPLE_COUNT, "TC2_NEGATIVE_CONFUSER", false, &res);
    if (!tc2) all_passed = false;

    // Test Case 3: Positive "ViKa"
    vika_v2_reset();
    bool tc3 = run_sample_stream(g_test_positive_sample, KWS_TEST_SAMPLE_COUNT, "TC3_POSITIVE_VIKA", true, &res);
    if (!tc3) all_passed = false;

    // Test Case 4: Cooldown & Reset Test
    ESP_LOGI(TAG, "\n--- STEP: TEST CASE 4 — COOLDOWN & ANTI-CHATTERING ---");
    // Feed positive sample immediately: must be BLOCKED by cooldown
    bool tc4_blocked = !run_sample_stream(g_test_positive_sample, KWS_TEST_SAMPLE_COUNT, "TC4_IMMEDIATE_RETRIGGER", false, &res);
    // Reset and feed positive: must DETECT
    vika_v2_reset();
    bool tc4_reset = run_sample_stream(g_test_positive_sample, KWS_TEST_SAMPLE_COUNT, "TC4_AFTER_RESET", true, &res);

    if (tc4_blocked && tc4_reset) {
        ESP_LOGI(TAG, "  Test Case 4 Result: [PASS] Cooldown and Reset work properly");
    } else {
        ESP_LOGE(TAG, "  Test Case 4 Result: [FAIL]");
        all_passed = false;
    }

    ESP_LOGI(TAG, "\n==================================================================");
    ESP_LOGI(TAG, "             STANDALONE VERIFICATION SUMMARY (BƯỚC 5)             ");
    ESP_LOGI(TAG, "==================================================================");
    ESP_LOGI(TAG, "  Overall Result:        %s", all_passed ? "ALL TESTS PASSED (100% READY)" : "FAILED");
    ESP_LOGI(TAG, "  Remaining Free SRAM:   %.2f KB", free_sram_after / 1024.0f);
    ESP_LOGI(TAG, "==================================================================");

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}
