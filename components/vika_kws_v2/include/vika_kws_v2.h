#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VIKA_V2_HOP_SAMPLES 320 // 20ms @ 16kHz
#define VIKA_V2_MAX_MICS    2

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
    bool valid;                // false: mic này không được xử lý ở khung vừa rồi
    vika_v2_status_t status;
    float score;               // Điểm xác suất [0.0, 1.0]
    int consecutive_hits;      // Số frame liên tiếp vượt ngưỡng
    int cooldown_left;         // Số frame cooldown còn lại
    float audio_rms;           // Năng lượng RMS của frame hiện tại
    bool vad_active;           // true nếu năng lượng vượt VAD Gate
    int64_t dsp_time_us;       // Thời gian trích xuất đặc trưng (chung cho các mic)
    int64_t nn_time_us;        // Thời gian suy luận TFLite Micro
    int64_t total_time_us;     // Tổng thời gian xử lý khung, gồm mọi mic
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
 * @brief Bật nhận wake word riêng trên mic thứ hai (gọi sau vika_v2_init()).
 *
 * Hai mic dùng chung model và tensor arena; chỉ thêm một bản trạng thái mạng
 * (vika_v2_second_mic_bytes(), ~20.9 KB SRAM nội) được hoán đổi giữa hai lần suy luận.
 */
esp_err_t vika_v2_enable_second_mic(void);

/** @brief Số byte SRAM mà vika_v2_enable_second_mic() sẽ cấp phát. */
size_t vika_v2_second_mic_bytes(void);

/** @brief Số mic đang có trạng thái wake word riêng (1 hoặc 2). */
int vika_v2_num_mics(void);

/**
 * @brief Xử lý một khung 20 ms (320 mẫu PCM16 @ 16 kHz) của từng mic.
 *
 * @param hop0 Mic 1.
 * @param hop1 Mic 2, hoặc NULL để bỏ qua mic 2 ở khung này. Khi có lại, mic 2
 *             bắt đầu từ trạng thái trắng.
 * @param res  Kết quả riêng của từng mic (res[1].valid = false nếu mic 2 bị bỏ qua).
 * @return VIKA_V2_DETECTED nếu có ít nhất một mic phát hiện wake word.
 */
vika_v2_status_t vika_v2_process_frame(const int16_t *hop0, const int16_t *hop1,
                                       vika_v2_result_t res[VIKA_V2_MAX_MICS]);

/**
 * @brief Đặt lại toàn bộ trạng thái mạng streaming (6 state tensors và bộ đếm, của mọi mic).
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

