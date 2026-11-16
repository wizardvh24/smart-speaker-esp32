#ifndef VIKA_FEATURES_H
#define VIKA_FEATURES_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VIKA_FEATURE_FRAMES         75
#define VIKA_FEATURE_BINS           40
#define VIKA_AUDIO_WINDOW_SAMPLES   24000
#define VIKA_WIN_LENGTH             480
#define VIKA_HOP_LENGTH             320
#define VIKA_FFT_SIZE               512

/**
 * @brief Khởi tạo bảng tra bit-reversal cho FFT.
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
 * @brief Trích xuất 1 frame Mel spectrogram (40 bins) từ 480 samples âm thanh PCM16.
 * @param frame_pcm480 Con trỏ 480 mẫu PCM16.
 * @param out_mel40 Con trỏ mảng 40 float lưu giá trị log-mel đã scale (x 0.125f).
 */
void vika_features_extract_single_frame(const int16_t frame_pcm480[VIKA_WIN_LENGTH], float out_mel40[VIKA_FEATURE_BINS]);

/**
 * @brief Trích xuất toàn bộ ma trận Log-Mel Spectrogram (40 dải Mel x 75 khung)
 *        từ buffer âm thanh 1.5 giây (24,000 mẫu PCM16 @ 16kHz).
 * @param pcm16 Con trỏ dữ liệu PCM16 độ dài 24,000 mẫu.
 * @param sample_count Số lượng mẫu (phải >= 24000).
 * @param out_logmel Ma trận đầu ra kích thước [40][75] (40 Mel bins x 75 frames).
 */
void vika_features_extract(const int16_t *pcm16, size_t sample_count, float out_logmel[VIKA_FEATURE_BINS][VIKA_FEATURE_FRAMES]);

#ifdef __cplusplus
}
#endif

#endif // VIKA_FEATURES_H
