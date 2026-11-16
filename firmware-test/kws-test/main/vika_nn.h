#ifndef VIKA_NN_H
#define VIKA_NN_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VIKA_NN_INPUT_FRAMES    49
#define VIKA_NN_INPUT_BINS      40
#define VIKA_NN_NUM_CLASSES     2

typedef struct {
    float prob_other;
    float prob_vika;
    int predicted_class;     // 0: other, 1: vika
    int64_t inference_time_us;
} vika_nn_output_t;

/**
 * @brief Khởi tạo mạng neural DS-CNN, cấp phát bộ nhớ đệm nội vi (Internal SRAM).
 * @return ESP_OK nếu thành công, ESP_ERR_NO_MEM nếu thiếu bộ nhớ.
 */
esp_err_t vika_nn_init(void);

/**
 * @brief Giải phóng bộ nhớ đệm của mạng neural.
 */
void vika_nn_deinit(void);

/**
 * @brief Chạy forward inference cho ma trận Log-Mel spectrogram [49][40].
 * @param logmel_49x40 Ma trận đặc trưng kích thước [49][40].
 * @param out Con trỏ cấu trúc chứa kết quả xác suất đầu ra.
 * @return ESP_OK nếu thành công.
 */
esp_err_t vika_nn_forward(const float logmel_49x40[VIKA_NN_INPUT_FRAMES][VIKA_NN_INPUT_BINS], vika_nn_output_t *out);

#ifdef __cplusplus
}
#endif

#endif // VIKA_NN_H
