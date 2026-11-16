#ifndef VIKA_NN_H
#define VIKA_NN_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VIKA_NN_INPUT_FRAMES    75
#define VIKA_NN_INPUT_BINS      40
#define VIKA_NN_NUM_CLASSES     2

typedef struct {
    float prob_other;
    float prob_vika;
    int predicted_class;     // 0: other, 1: vika
    int64_t inference_time_us;
} vika_nn_output_t;

/**
 * @brief Khởi tạo mạng neural DS-CNN v2 (Zero-PSRAM, 100% SRAM tĩnh).
 * @return ESP_OK nếu thành công.
 */
esp_err_t vika_nn_init(void);

/**
 * @brief Đặt lại trạng thái bộ đệm streaming về 0.
 */
void vika_nn_reset_state(void);

/**
 * @brief Giải phóng bộ nhớ đệm của mạng neural.
 */
void vika_nn_deinit(void);

/**
 * @brief Suy luận 1 frame Mel spectrogram (40 bins) thời gian thực (chỉ mất ~1.0 ms).
 * @param mel40 Mảng 40 đặc trưng Mel đã scale.
 * @param out_prob Con trỏ nhận xác suất ViKa [0.0, 1.0].
 * @return ESP_OK nếu thành công.
 */
esp_err_t vika_nn_stream_step(const float mel40[VIKA_NN_INPUT_BINS], float *out_prob);

/**
 * @brief Chạy forward inference cho toàn bộ cửa sổ Log-Mel spectrogram [40][75].
 * @param logmel_40x75 Ma trận đặc trưng kích thước [40 dải Mel][75 khung].
 * @param out Con trỏ cấu trúc chứa kết quả xác suất đầu ra.
 * @return ESP_OK nếu thành công.
 */
esp_err_t vika_nn_forward(const float logmel_40x75[VIKA_NN_INPUT_BINS][VIKA_NN_INPUT_FRAMES], vika_nn_output_t *out);

#ifdef __cplusplus
}
#endif

#endif // VIKA_NN_H
