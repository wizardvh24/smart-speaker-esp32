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

typedef struct {
    float history[VIKA_HISTORY_SAMPLES];
    uint16_t bit_rev[VIKA_FFT_SIZE];
    float windowed[VIKA_FFT_SIZE];
    float re[VIKA_FFT_SIZE];
    float im[VIKA_FFT_SIZE];
    float power[VIKA_FRONTEND_SPEC_BINS];
    bool initialized;
} vika_frontend_t;

/**
 * @brief Khởi tạo module trích xuất đặc trưng Mel Spectrogram.
 */
void vika_frontend_init(vika_frontend_t *fe);

/**
 * @brief Đặt lại bộ đệm lịch sử âm thanh (zero-fill).
 */
void vika_frontend_reset(vika_frontend_t *fe);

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
 * @brief Xử lý một hop 320 mẫu (20ms) thành 40 giá trị Mel INT8 đã lượng tử hóa (scale 0.125, zp 0).
 * 
 * @param fe Con trỏ struct frontend.
 * @param hop320 320 mẫu âm thanh 16-bit PCM @ 16kHz.
 * @param out_q40 Mảng 40 phần tử int8_t nhận kết quả lượng tử hóa để đưa thẳng vào TFLite.
 */
void vika_frontend_process_hop(vika_frontend_t *fe, const int16_t hop320[VIKA_HOP_SAMPLES], int8_t out_q40[VIKA_MEL_BINS]);

#ifdef __cplusplus
}
#endif

