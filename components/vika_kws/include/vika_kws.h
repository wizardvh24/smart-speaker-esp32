#ifndef VIKA_KWS_H
#define VIKA_KWS_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VIKA_KWS_SAMPLE_RATE     16000
#define VIKA_KWS_WINDOW_SAMPLES  24000 // 1.5 seconds @ 16kHz (75 frames x 320 hop)

/**
 * @brief Trạng thái phát hiện từ khóa thức tỉnh ViKa.
 */
typedef enum {
    VIKA_KWS_NO_DETECTION = 0,
    VIKA_KWS_DETECTED     = 1,
    VIKA_KWS_ERROR        = -1
} vika_kws_status_t;

/**
 * @brief Cấu hình hoạt động của adapter KWS.
 */
typedef struct {
    float threshold;             // Ngưỡng xác suất ViKa (mặc định 0.55f)
    int patience;                // Số khung liên tiếp vượt ngưỡng để kích hoạt (mặc định 1)
    int cooldown_frames;         // Khung thời gian làm nguội chống chattering (mặc định 8)
    float vad_energy_threshold;  // Ngưỡng năng lượng RMS VAD Gate (mặc định 0.008f)
} vika_kws_config_t;

/**
 * @brief Kết quả chi tiết sau khi xử lý một cửa sổ âm thanh.
 */
typedef struct {
    vika_kws_status_t status;
    float score;                 // Điểm xác suất ViKa [0.0, 1.0]
    int consecutive_hits;        // Số khung liên tiếp vượt ngưỡng
    int cooldown_left;           // Số khung cooldown còn lại
    float audio_rms;             // Năng lượng RMS của cửa sổ âm thanh
    bool vad_active;             // true nếu năng lượng vượt VAD Gate
    int64_t dsp_time_us;         // Thời gian trích xuất Mel spectrogram (us)
    int64_t nn_time_us;          // Thời gian forward inference (us)
    int64_t total_time_us;       // Tổng thời gian xử lý toàn bộ cửa sổ (us)
} vika_kws_result_t;

/**
 * @brief Khởi tạo adapter KWS với cấu hình chuẩn mặc định.
 * @return ESP_OK nếu thành công.
 */
esp_err_t vika_kws_init(void);

/**
 * @brief Khởi tạo adapter KWS với cấu hình tùy chỉnh.
 * @param config Con trỏ cấu hình tùy chỉnh.
 * @return ESP_OK nếu thành công.
 */
esp_err_t vika_kws_init_with_config(const vika_kws_config_t *config);

/**
 * @brief Xử lý một cửa sổ âm thanh 16-bit PCM mono 16kHz (24,000 mẫu = 1.5 giây).
 * @param pcm16 Con trỏ mảng âm thanh PCM 16-bit.
 * @param sample_count Số lượng mẫu (phải >= 24,000).
 * @param result Con trỏ cấu trúc kết quả chi tiết (có thể NULL).
 * @return VIKA_KWS_DETECTED nếu phát hiện "ViKa",
 *         VIKA_KWS_NO_DETECTION nếu không có từ khóa hoặc năng lượng thấp,
 *         VIKA_KWS_ERROR nếu buffer không hợp lệ hoặc lỗi suy luận.
 */
vika_kws_status_t vika_kws_process_audio(const int16_t *pcm16, size_t sample_count, vika_kws_result_t *result);

/**
 * @brief Đặt lại (reset) toàn bộ trạng thái cửa sổ, bộ đếm trigger và cooldown.
 */
void vika_kws_reset(void);

/**
 * @brief Lấy cấu hình hoạt động hiện tại của KWS adapter.
 */
const vika_kws_config_t* vika_kws_get_config(void);

/**
 * @brief Giải phóng bộ nhớ và tài nguyên của module KWS.
 */
void vika_kws_deinit(void);

#ifdef __cplusplus
}
#endif

#endif // VIKA_KWS_H
