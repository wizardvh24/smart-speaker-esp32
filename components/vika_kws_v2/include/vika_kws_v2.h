#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VIKA_V2_HOP_SAMPLES 320 // 20ms @ 16kHz

typedef enum {
    VIKA_V2_NO_DETECTION = 0,
    VIKA_V2_DETECTED     = 1,
    VIKA_V2_ERROR        = -1
} vika_v2_status_t;

typedef struct {
    float threshold;           // Ngưỡng xác suất phát hiện (mặc định 0.55f)
    int patience;              // Số frame liên tiếp vượt ngưỡng để kích hoạt (mặc định 2)
    int cooldown_frames;       // Số frame cooldown chống chattering (mặc định 15)
    float vad_threshold;       // Ngưỡng năng lượng RMS VAD Gate (mặc định 0.008f)
    uint8_t *tensor_arena;     // Con trỏ vùng nhớ Tensor Arena (phải >= 100 KB)
    size_t tensor_arena_size;  // Kích thước vùng nhớ Tensor Arena (ví dụ 102400)
} vika_v2_config_t;

typedef struct {
    vika_v2_status_t status;
    float score;               // Điểm xác suất [0.0, 1.0]
    int consecutive_hits;      // Số frame liên tiếp vượt ngưỡng
    int cooldown_left;         // Số frame cooldown còn lại
    float audio_rms;           // Năng lượng RMS của frame hiện tại
    bool vad_active;           // true nếu năng lượng vượt VAD Gate
    int64_t dsp_time_us;       // Thời gian trích xuất đặc trưng Mel Spectrogram
    int64_t nn_time_us;        // Thời gian suy luận TFLite Micro
    int64_t total_time_us;     // Tổng thời gian xử lý frame
} vika_v2_result_t;

/**
 * @brief Điền cfg bằng tham số mặc định của model đang được build (từ Kconfig).
 *
 * Lấp mọi trường TRỪ tensor_arena và tensor_arena_size — caller phải tự cấp phát
 * arena rồi gán hai trường đó trước khi gọi vika_v2_init().
 */
void vika_v2_get_default_config(vika_v2_config_t *cfg);

/**
 * @brief Tên model đang được biên dịch vào firmware, dùng để in log.
 */
const char *vika_v2_model_name(void);

/**
 * @brief Khởi tạo module KWS v2 với TFLite Micro runtime chuẩn.
 */
esp_err_t vika_v2_init(const vika_v2_config_t *cfg);

/**
 * @brief Xử lý một frame âm thanh 320 mẫu PCM16 (20ms @ 16kHz) - Real-time Streaming.
 * 
 * @param hop320 Mảng 320 mẫu PCM16.
 * @param result Con trỏ struct nhận kết quả đo đạc chi tiết (có thể NULL).
 * @return vika_v2_status_t VIKA_V2_DETECTED nếu phát hiện "ViKa", ngược lại VIKA_V2_NO_DETECTION.
 */
vika_v2_status_t vika_v2_process_frame(const int16_t hop320[VIKA_V2_HOP_SAMPLES], vika_v2_result_t *result);

/**
 * @brief Đặt lại toàn bộ trạng thái mạng streaming (cả 6 state tensors và bộ đếm).
 */
void vika_v2_reset(void);

/**
 * @brief Bù mức đầu vào: mic đang bị hạ gain k lần (vd khi loa phát, để tiếng
 *        loa không cắt đỉnh) thì đặt k; bình thường 1.0. Áp dụng từ khung kế tiếp.
 */
void vika_v2_set_input_gain(float gain);

/**
 * @brief Giải phóng bộ nhớ và tài nguyên của KWS v2.
 */
void vika_v2_deinit(void);

#ifdef __cplusplus
}
#endif

