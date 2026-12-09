#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"
#include "audio_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t total_frames;
    uint32_t total_bytes;
    uint32_t expected_bytes;
    uint32_t dropped_bytes;   /* So byte bi bo vi RingBuffer day — phai bang 0 */
    double   sum_rms;
    double   last_rms;
    bool     is_active;
} audio_output_stats_t;

/**
 * @brief Callback goi khi loa da phat xong mau cuoi va I2S da tat.
 *
 * ServerVika yeu cau gui playback_complete SAU khi phat xong, khong phai khi
 * nhan response_end — day la tin hieu de lam viec do.
 *
 * @param played_bytes So byte PCM thuc su da day ra I2S (played_samples * 2).
 * @param ctx          Con tro nguoi dung dua vao luc dang ky.
 */
typedef void (*audio_output_done_cb_t)(uint32_t played_bytes, void *ctx);

/**
 * @brief Dang ky callback bao da phat xong. Truyen NULL de go.
 */
void audio_output_set_done_cb(audio_output_done_cb_t cb, void *ctx);

/**
 * @brief Khởi tạo module Audio Output (Milestone 12 & chuẩn bị I2S TX MAX98357A ở Milestone 13).
 * 
 * @return esp_err_t ESP_OK nếu thành công.
 */
esp_err_t audio_output_init(void);

/**
 * @brief Bắt đầu phiên tiếp nhận và phát audio downlink.
 * 
 * @param expected_bytes Số byte PCM dự kiến nhận (từ thông điệp audio_downlink_start).
 * @return esp_err_t ESP_OK nếu thành công.
 */
esp_err_t audio_output_start(uint32_t expected_bytes);

/**
 * @brief Ghi dữ liệu PCM downlink nhận được từ Server vào Audio Output.
 *        - Milestone 12: Kiểm tra định dạng frame, tính toán RMS và thống kê thông lượng dữ liệu.
 *        - Milestone 13: Đẩy trực tiếp mẫu âm thanh ra phần cứng I2S TX (MAX98357A).
 * 
 * @param data Con trỏ dữ liệu PCM 16-bit (S16LE).
 * @param len Kích thước dữ liệu (bytes).
 * @return esp_err_t ESP_OK nếu ghi thành công.
 */
esp_err_t audio_output_write(const void *data, size_t len);

/**
 * @brief Dừng phiên audio downlink và in báo cáo thống kê hoàn tất.
 * 
 * @return esp_err_t ESP_OK nếu thành công.
 */
esp_err_t audio_output_stop(void);

/**
 * @brief Dừng loa NGAY (ngắt lời): bỏ toàn bộ audio còn trong jitter buffer,
 *        ngắt câu đáp / chime đang phát. Khác audio_output_stop() là phát nốt.
 *        Callback done vẫn được gọi (backend đang hủy sẽ bỏ qua nó).
 */
esp_err_t audio_output_abort(void);

/**
 * @brief Mức tiếng loa vừa phát (RMS 0..1 sau âm lượng, trung bình ~300 ms);
 *        0 khi không phát. Dùng để ước lượng tiếng vọng lọt vào mic.
 */
float audio_output_recent_rms(void);

/**
 * @brief Hạ âm lượng tạm thời (ducking) khi người dùng nói chen vào lúc loa
 *        đang phát: gain 0..1 nhân thêm vào âm lượng hiện tại; 1.0 = bình
 *        thường. Không đổi mức âm lượng của nút bấm. Tự về 1.0 khi phát xong.
 */
void audio_output_duck(float gain);
bool audio_output_is_ducked(void);

/**
 * @brief Giải phóng tài nguyên Audio Output.
 * 
 * @return esp_err_t ESP_OK nếu thành công.
 */
esp_err_t audio_output_deinit(void);

/**
 * @brief Phát âm báo khởi động (Power-on Chime) hoặc kiểm tra loa.
 * 
 * @return esp_err_t ESP_OK nếu phát thành công.
 */
esp_err_t audio_output_play_chime(void);

/**
 * @brief Phát âm ting báo hiệu ngắn (Nốt C6 1046Hz, 80ms) khi loa bắt đầu mở mic lắng nghe.
 * 
 * @return esp_err_t ESP_OK nếu thành công.
 */
esp_err_t audio_output_play_listen_beep(void);

/**
 * @brief Phát một đoạn PCM mono 16 kHz s16 (ví dụ câu đáp "Có em") rồi CHỜ phát xong.
 *
 * Hàm chỉ trả về khi mẫu cuối đã thực sự ra loa (đã đẩy hết DMA), nên caller có
 * thể mở mic ngay sau đó mà không thu lại tiếng của chính loa.
 * Từ chối (ESP_ERR_INVALID_STATE) nếu đang phát audio của server.
 * audio_output_stop() gọi trong lúc phát sẽ ngắt clip ngay; khi đó hàm cũng trả
 * ESP_ERR_INVALID_STATE để caller biết clip bị ngắt.
 */
esp_err_t audio_output_play_pcm(const int16_t *pcm, size_t num_samples);

/**
 * @brief Phát PCM 16 kHz mono theo kiểu luồng (giải mã tới đâu phát tới đó), cùng
 *        cơ chế với audio_output_play_pcm(): ghi thẳng I2S, bị ngắt bởi
 *        audio_output_abort() / wake word.
 *        begin() trả ESP_ERR_INVALID_STATE nếu loa đang bận. write() trả
 *        ESP_ERR_INVALID_STATE khi đã bị ngắt (vẫn phải gọi end()). end() chờ mẫu
 *        cuối ra khỏi loa, trả ESP_ERR_INVALID_STATE nếu đã bị ngắt.
 */
esp_err_t audio_output_pcm_stream_begin(void);
esp_err_t audio_output_pcm_stream_write(const int16_t *pcm, size_t num_samples);
esp_err_t audio_output_pcm_stream_end(void);

/**
 * @brief Phát một âm sine kiểm tra phần cứng loa MAX98357A.
 * 
 * @param freq_hz Tần số sóng sine (Hz), ví dụ 440, 1000.
 * @param duration_ms Thời lượng phát (mili giây).
 * @return esp_err_t ESP_OK nếu thành công.
 */
esp_err_t audio_output_play_test_tone(float freq_hz, uint32_t duration_ms);

/**
 * @brief Điều chỉnh âm lượng phần mềm (Software Volume).
 * 
 * @param volume Hệ số âm lượng (0.0f đến 1.0f).
 */
void audio_output_set_volume(float volume);

/**
 * @brief Lấy âm lượng hiện tại của loa.
 * 
 * @return float Hệ số âm lượng (0.0f đến 1.0f).
 */
float audio_output_get_volume(void);

/**
 * @brief Tăng/giảm âm lượng một lượng delta (ví dụ +0.10f hoặc -0.10f).
 *        Phát âm beep nhẹ phản hồi nếu loa đang rảnh.
 * 
 * @param delta Lượng thay đổi âm lượng (+0.10f hoặc -0.10f).
 * @return float Âm lượng mới sau khi điều chỉnh.
 */
float audio_output_adjust_volume(float delta);

/**
 * @brief Kiểm tra xem Audio Output có đang trong phiên nhận downlink hay không.
 * 
 * @return true nếu đang hoạt động, false nếu không.
 */
bool audio_output_is_active(void);

/**
 * @brief Lấy thống kê hiện tại của Audio Output.
 * 
 * @param stats Con trỏ lưu thông tin thống kê.
 */
void audio_output_get_stats(audio_output_stats_t *stats);

#ifdef __cplusplus
}
#endif
