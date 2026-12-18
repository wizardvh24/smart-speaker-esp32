#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VIKA_HOP_SAMPLES    320
#define VIKA_FRAME_SAMPLES  480
#define VIKA_HISTORY_SAMPLES (VIKA_FRAME_SAMPLES - VIKA_HOP_SAMPLES) // 160
#define VIKA_MEL_BINS       40
#define VIKA_FFT_SIZE       512

#include "vika_frontend_tables.h"

#define VIKA_FRONTEND_MAX_CH 2

/* Chỉ history là riêng từng mic; re/im/power là vùng nháp dùng chung. */
typedef struct {
    float history[VIKA_FRONTEND_MAX_CH][VIKA_HISTORY_SAMPLES];
    float re[VIKA_FFT_SIZE];
    float im[VIKA_FFT_SIZE];
    float power[VIKA_FRONTEND_SPEC_BINS];
} vika_frontend_t;

/**
 * @brief Khởi tạo module trích xuất đặc trưng Mel Spectrogram.
 */
void vika_frontend_init(vika_frontend_t *fe);

/**
 * @brief Đặt lại bộ đệm lịch sử âm thanh (zero-fill) của mọi mic.
 */
void vika_frontend_reset(vika_frontend_t *fe);

/** @brief Đặt lại lịch sử của một mic. */
void vika_frontend_reset_ch(vika_frontend_t *fe, int ch);

/**
 * @brief Tính RMS năng lượng của một hop 320 mẫu PCM16.
 */
float vika_frontend_calculate_rms(const int16_t hop320[VIKA_HOP_SAMPLES]);

/**
 * @brief Hệ số bù mức đầu vào (mặc định 1.0). Mic bị hạ gain k lần thì đặt k để
 *        KWS (log-mel không chuẩn hoá) vẫn thấy đúng mức như bình thường.
 */
void vika_frontend_set_input_gain(float gain);

/**
 * @brief Xử lý một hop 320 mẫu (20ms) của 1 hoặc 2 mic thành 40 giá trị Mel INT8 mỗi mic
 *        (scale 0.125, zp 0).
 *
 * Hai mic dùng chung MỘT phép FFT phức (mic 1 ở phần thực, mic 2 ở phần ảo) rồi
 * tách phổ bằng tính đối xứng, nên mic thứ hai gần như không tốn thêm FFT.
 *
 * @param hop_a, hop_b 320 mẫu PCM16 @ 16 kHz; hop_b = NULL nếu chỉ có một mic.
 * @param out_a, out_b 40 phần tử int8_t đưa thẳng vào TFLite; out_b bỏ qua khi hop_b = NULL.
 */
void vika_frontend_process_hop(vika_frontend_t *fe,
                               const int16_t *hop_a, const int16_t *hop_b,
                               int8_t out_a[VIKA_MEL_BINS], int8_t out_b[VIKA_MEL_BINS]);

#ifdef __cplusplus
}
#endif

