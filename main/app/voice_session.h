#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "voice_backend.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DEFAULT_RECORDING_SESSION_SEC 10 // Mặc định ghi âm 10 giây mỗi phiên câu hỏi (vừa đủ tự nhiên, phản hồi nhanh)

/**
 * @brief Khởi tạo module Voice Session và cấp phát sẵn RingBuffer lúc boot để không bao giờ bị lỗi thiếu RAM khi bấm nút.
 */
esp_err_t voice_session_init(void);

/**
 * @brief Đặt điểm wake word cho lượt sắp tới (gửi trong session_start của ServerVika).
 *
 * Gọi ngay trước voice_session_handle_user_trigger() khi trigger đến từ KWS.
 * Trigger từ nút bấm / cảm ứng không cần gọi; điểm sẽ là 0.
 */
void voice_session_set_wake_score(float score);

/**
 * @brief Dừng thu âm kèm lý do, dùng cho input_end của ServerVika.
 *
 * Backend gọi hàm này khi server gửi input_stop, để lý do của server được
 * phản ánh đúng trong input_end.
 */
esp_err_t voice_session_stop_streaming_reason(voice_end_reason_t reason);

/**
 * @brief Đăng ký KWS Queue handle để voice_session có thể re-register vào dispatcher sau khi session kết thúc.
 * @param kws_queue Handle Queue KWS từ main.c
 */
void voice_session_set_kws_queue(QueueHandle_t kws_queue);

/**
 * @brief Bắt đầu một phiên ghi âm có giới hạn thời gian để test xuất file WAV trên server (Milestone 7).
 *        Sau khi đủ thời gian, ESP32 tự động gửi audio_end để server lưu file WAV.
 * 
 * @param duration_sec Thời gian ghi âm (giây). Nếu = 0 sẽ stream liên tục không dừng.
 * @return esp_err_t ESP_OK nếu khởi tạo task thành công.
 */
esp_err_t voice_session_start_recording(uint32_t duration_sec);

/**
 * @brief Bắt đầu stream liên tục không giới hạn thời gian (Milestone 6).
 * 
 * @return esp_err_t ESP_OK nếu khởi tạo task stream thành công.
 */
esp_err_t voice_session_start_streaming(void);

/**
 * @brief Dừng truyền luồng âm thanh và gửi thông báo audio_end lên server.
 * 
 * @return esp_err_t ESP_OK nếu dừng thành công.
 */
esp_err_t voice_session_stop_streaming(void);

/**
 * @brief Kiểm tra trạng thái luồng stream âm thanh.0
 * 
 * @return true nếu đang stream/thu âm, false nếu không.
 */
bool voice_session_is_streaming(void);

/**
 * @brief Điều phối sự kiện người dùng tương tác (nhấn nút BOOT).
 *        - Nếu loa đang phát (DOWNLINK ACTIVE) -> Dừng phát ngay (Barge-in).
 *        - Nếu đang thu âm (RECORDING) -> Dừng thu ngay để chốt câu hỏi (Manual Stop).
 *        - Nếu đang rảnh (IDLE) -> Kích hoạt âm báo ting và mở mic thu âm phiên mới.
 */
void voice_session_handle_user_trigger(void);

/**
 * @brief true (một lần) nếu có yêu cầu reset trạng thái KWS. Chỉ kws_task gọi,
 *        rồi tự gọi vika_v2_reset() - không reset KWS từ task khác khi nó đang
 *        suy luận (KWS giờ chạy cả lúc đang thu để ngắt lời).
 */
bool voice_session_take_kws_reset(void);

#ifdef __cplusplus
}
#endif
