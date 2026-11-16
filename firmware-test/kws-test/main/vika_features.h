#ifndef VIKA_FEATURES_H
#define VIKA_FEATURES_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VIKA_FEATURE_FRAMES         49
#define VIKA_FEATURE_BINS           40
#define VIKA_AUDIO_WINDOW_SAMPLES   16000
#define VIKA_WIN_LENGTH             480
#define VIKA_HOP_LENGTH             320
#define VIKA_FFT_SIZE               512

/**
 * @brief Khởi tạo bảng tra bit-reversal và sin/cos cho FFT.
 */
void vika_features_init(void);

/**
 * @brief Tính Root-Mean-Square (RMS) năng lượng của buffer âm thanh để làm VAD Gate.
 * @param pcm16 Con trỏ buffer âm thanh 16-bit PCM.
 * @param sample_count Số lượng mẫu trong buffer.
 * @return Giá trị RMS chuẩn hóa trong khoảng [0.0, 1.0].
 */
float vika_audio_calculate_rms(const int16_t *pcm16, size_t sample_count);

/**
 * @brief Trích xuất ma trận Log-Mel Spectrogram chuẩn hóa (49 khung x 40 dải Mel)
 *        từ buffer âm thanh 1.0 giây (16,000 mẫu PCM16 @ 16kHz).
 * @param pcm16 Con trỏ dữ liệu PCM16 độ dài 16,000 mẫu.
 * @param sample_count Số lượng mẫu (phải >= 16000).
 * @param out_logmel Ma trận đầu ra kích thước [49][40].
 */
void vika_features_extract(const int16_t *pcm16, size_t sample_count, float out_logmel[VIKA_FEATURE_FRAMES][VIKA_FEATURE_BINS]);

#ifdef __cplusplus
}
#endif

#endif // VIKA_FEATURES_H
