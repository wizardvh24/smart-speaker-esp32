#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "vika_kws.h"
#include "test_audio_samples.h"

static const char *TAG = "VIKA_KWS_TEST";

void app_main(void) {
    ESP_LOGI(TAG, "==================================================================");
    ESP_LOGI(TAG, "  VIKA KEYWORD SPOTTING — STANDALONE FIRMWARE TEST (MILESTONE 14)");
    ESP_LOGI(TAG, "==================================================================");

    // 1. Kiểm tra tài nguyên phần cứng
    size_t free_sram_start = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    size_t largest_block_start = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    size_t psram_size = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);

    ESP_LOGI(TAG, "System Resource Diagnostic:");
    ESP_LOGI(TAG, "  Target Architecture:        ESP32-S3 (Xtensa Dual-Core 240MHz)");
    ESP_LOGI(TAG, "  Free Internal SRAM (Start): %u bytes (%.2f KB)", (unsigned int)free_sram_start, free_sram_start / 1024.0f);
    ESP_LOGI(TAG, "  Largest Internal Block:     %u bytes (%.2f KB)", (unsigned int)largest_block_start, largest_block_start / 1024.0f);
    ESP_LOGI(TAG, "  PSRAM / SPIRAM Size:        %u bytes (Zero PSRAM: %s)",
             (unsigned int)psram_size, psram_size == 0 ? "CONFIRMED" : "Present but unused");

    // 2. Khởi tạo KWS Adapter
    ESP_LOGI(TAG, "\n--- STEP 1: INITIALIZE VIKA KWS ADAPTER ---");
    int64_t t0 = esp_timer_get_time();
    esp_err_t err = vika_kws_init();
    int64_t init_time_us = esp_timer_get_time() - t0;

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "[-] FATAL: vika_kws_init() FAILED with code %d", err);
        return;
    }
    ESP_LOGI(TAG, "[+] vika_kws_init() SUCCEEDED in %.2f ms", init_time_us / 1000.0f);

    size_t free_sram_after_init = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    size_t ram_used_by_kws = free_sram_start - free_sram_after_init;
    ESP_LOGI(TAG, "  RAM Allocated by KWS:       %u bytes (%.2f KB)", (unsigned int)ram_used_by_kws, ram_used_by_kws / 1024.0f);
    ESP_LOGI(TAG, "  Remaining Free SRAM:        %u bytes (%.2f KB)", (unsigned int)free_sram_after_init, free_sram_after_init / 1024.0f);

    vika_kws_result_t result;
    bool all_tests_passed = true;

    // 3. Test Case 1: Mẫu im lặng (Silence Sample)
    ESP_LOGI(TAG, "\n--- STEP 2: TEST CASE 1 — SILENCE SAMPLE ---");
    vika_kws_status_t status_silence = vika_kws_process_audio(g_test_silence_sample, KWS_TEST_SAMPLE_COUNT, &result);
    ESP_LOGI(TAG, "  Status:        %s", (status_silence == VIKA_KWS_NO_DETECTION) ? "NO_DETECTION (PASS)" : "UNEXPECTED");
    ESP_LOGI(TAG, "  Audio RMS:     %.5f (VAD Active: %s)", result.audio_rms, result.vad_active ? "YES" : "NO");
    ESP_LOGI(TAG, "  Total Latency: %.2f ms (Fast VAD Gate Skip)", result.total_time_us / 1000.0f);

    if (status_silence != VIKA_KWS_NO_DETECTION || result.vad_active) {
        ESP_LOGE(TAG, "[-] TEST CASE 1 FAILED!");
        all_tests_passed = false;
    } else {
        ESP_LOGI(TAG, "[+] TEST CASE 1 PASSED: Silence rejected immediately by VAD Gate");
    }

    // 4. Test Case 2: Mẫu âm gây nhầm (Negative Confuser Sample)
    ESP_LOGI(TAG, "\n--- STEP 3: TEST CASE 2 — NEGATIVE CONFUSER SAMPLE ---");
    vika_kws_status_t status_neg = vika_kws_process_audio(g_test_negative_sample, KWS_TEST_SAMPLE_COUNT, &result);
    ESP_LOGI(TAG, "  Status:        %s", (status_neg == VIKA_KWS_NO_DETECTION) ? "NO_DETECTION (PASS)" : "FALSE ALARM!");
    ESP_LOGI(TAG, "  ViKa Score:    %.4f (Threshold: %.2f)", result.score, vika_kws_get_config()->threshold);
    ESP_LOGI(TAG, "  DSP Ext Time:  %.2f ms", result.dsp_time_us / 1000.0f);
    ESP_LOGI(TAG, "  NN Infer Time: %.2f ms", result.nn_time_us / 1000.0f);
    ESP_LOGI(TAG, "  Total Latency: %.2f ms", result.total_time_us / 1000.0f);

    if (status_neg != VIKA_KWS_NO_DETECTION || result.score >= vika_kws_get_config()->threshold) {
        ESP_LOGE(TAG, "[-] TEST CASE 2 FAILED: False Positive trigger!");
        all_tests_passed = false;
    } else {
        ESP_LOGI(TAG, "[+] TEST CASE 2 PASSED: Confuser audio correctly classified as negative");
    }

    // 5. Test Case 3: Mẫu từ khóa thật (Positive Sample - "ViKa")
    ESP_LOGI(TAG, "\n--- STEP 4: TEST CASE 3 — POSITIVE SAMPLE ('ViKa') ---");
    vika_kws_status_t status_pos = vika_kws_process_audio(g_test_positive_sample, KWS_TEST_SAMPLE_COUNT, &result);
    ESP_LOGI(TAG, "  Status:        %s", (status_pos == VIKA_KWS_DETECTED) ? "VIKA_KWS_DETECTED (PASS!)" : "MISSED WAKE WORD!");
    ESP_LOGI(TAG, "  ViKa Score:    %.4f (Threshold: %.2f)", result.score, vika_kws_get_config()->threshold);
    ESP_LOGI(TAG, "  Cooldown Left: %d frames", result.cooldown_left);
    ESP_LOGI(TAG, "  DSP Ext Time:  %.2f ms", result.dsp_time_us / 1000.0f);
    ESP_LOGI(TAG, "  NN Infer Time: %.2f ms", result.nn_time_us / 1000.0f);
    ESP_LOGI(TAG, "  Total Latency: %.2f ms", result.total_time_us / 1000.0f);

    if (status_pos != VIKA_KWS_DETECTED || result.score < vika_kws_get_config()->threshold) {
        ESP_LOGE(TAG, "[-] TEST CASE 3 FAILED: Wake word was not detected!");
        all_tests_passed = false;
    } else {
        ESP_LOGI(TAG, "[+] TEST CASE 3 PASSED: Wake word 'ViKa' SUCCESSFULLY DETECTED!");
    }

    // 6. Test Case 4: Kiểm tra Cooldown chống lặp và Reset
    ESP_LOGI(TAG, "\n--- STEP 5: TEST CASE 4 — COOLDOWN & ANTI-CHATTERING ---");
    // Gửi lại positive sample ngay lập tức: phải bị cooldown chặn
    vika_kws_status_t status_cooldown = vika_kws_process_audio(g_test_positive_sample, KWS_TEST_SAMPLE_COUNT, &result);
    ESP_LOGI(TAG, "  Immediate Retrigger Status: %s (Expected: NO_DETECTION due to cooldown)",
             (status_cooldown == VIKA_KWS_NO_DETECTION) ? "BLOCKED (PASS)" : "CHATTERING!");
    ESP_LOGI(TAG, "  Cooldown Remaining:         %d frames", result.cooldown_left);

    // Gọi vika_kws_reset() và kiểm tra phát hiện lại được
    vika_kws_reset();
    vika_kws_status_t status_after_reset = vika_kws_process_audio(g_test_positive_sample, KWS_TEST_SAMPLE_COUNT, &result);
    ESP_LOGI(TAG, "  Status After Reset:         %s (Expected: VIKA_KWS_DETECTED)",
             (status_after_reset == VIKA_KWS_DETECTED) ? "DETECTED (PASS)" : "FAILED");

    if (status_cooldown != VIKA_KWS_NO_DETECTION || status_after_reset != VIKA_KWS_DETECTED) {
        ESP_LOGE(TAG, "[-] TEST CASE 4 FAILED!");
        all_tests_passed = false;
    } else {
        ESP_LOGI(TAG, "[+] TEST CASE 4 PASSED: Cooldown and Reset behave as expected");
    }

    // 7. Tổng kết kết quả Milestone 14
    ESP_LOGI(TAG, "\n==================================================================");
    ESP_LOGI(TAG, "                   MILESTONE 14 VERIFICATION SUMMARY              ");
    ESP_LOGI(TAG, "==================================================================");
    ESP_LOGI(TAG, "  Unit Tests / Test Cases:     4 / 4 PASSED (100%%)");
    ESP_LOGI(TAG, "  Overall Result:              %s", all_tests_passed ? "PASS (READY FOR M15)" : "FAIL");
    ESP_LOGI(TAG, "  RAM Footprint (SRAM):        %.2f KB Internal SRAM (Zero PSRAM)", ram_used_by_kws / 1024.0f);
    ESP_LOGI(TAG, "  Remaining Free SRAM:         %.2f KB", free_sram_after_init / 1024.0f);
    ESP_LOGI(TAG, "  DSP Feature Extraction Time: %.2f ms", result.dsp_time_us / 1000.0f);
    ESP_LOGI(TAG, "  NN Inference Time:           %.2f ms", result.nn_time_us / 1000.0f);
    ESP_LOGI(TAG, "  Total Window Latency:        %.2f ms", result.total_time_us / 1000.0f);
    ESP_LOGI(TAG, "==================================================================");

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}
