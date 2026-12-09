#pragma once

/*
 * Lớp backend thoại dùng chung.
 *
 * voice_session.c chỉ gọi qua API này; implementation được CMake chọn theo Kconfig:
 *   CONFIG_VOICE_BACKEND_VIKA   -> vika_backend.c   (ServerVika gateway /v1/voice)
 *   CONFIG_VOICE_BACKEND_LEGACY -> legacy_backend.c (server Python trong server/)
 * Chỉ một file được biên dịch, không có #ifdef rải rác trong logic phiên.
 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Lý do kết thúc đầu vào mic — khớp với trường reason của input_end trong ServerVika. */
typedef enum {
    VOICE_END_SILENCE = 0,  /* server bao im lang (input_stop reason=silence) */
    VOICE_END_NO_SPEECH,    /* server khong nghe thay tieng noi */
    VOICE_END_LIMIT,        /* cham tran thoi luong */
    VOICE_END_MANUAL,       /* nguoi dung bam nut / wake word dung */
} voice_end_reason_t;

/** Khởi tạo backend (chưa kết nối). */
esp_err_t voice_backend_init(void);

/** Bắt đầu kết nối tới server. */
esp_err_t voice_backend_start(void);

/** Transport đã kết nối chưa. */
bool voice_backend_is_connected(void);

/**
 * @brief Mở một lượt thoại mới.
 *
 * @param wake_score        Điểm wake word [0,1] — ServerVika yêu cầu số hữu hạn.
 * @param pre_roll_samples  Số mẫu pre-roll sẽ được gửi trước thời điểm wake.
 */
esp_err_t voice_backend_begin_turn(float wake_score, uint32_t pre_roll_samples);

/**
 * @brief Chờ tới khi được phép gửi PCM.
 *
 * ServerVika cấm gửi audio trước khi nhận session_ready. Backend legacy trả về
 * ESP_OK ngay lập tức.
 */
esp_err_t voice_backend_wait_ready(uint32_t timeout_ms);

/**
 * @brief Gửi một chunk PCM s16le 16 kHz mono.
 *
 * @return Số byte PCM đã gửi, hoặc <= 0 nếu lỗi.
 */
int voice_backend_send_audio(const uint8_t *pcm, size_t len);

/** Kết thúc đầu vào mic của lượt hiện tại. */
esp_err_t voice_backend_end_turn(voice_end_reason_t reason);

/** Hủy lượt đang chạy: dừng loa NGAY (không phát nốt bộ đệm), gửi cancel, và
 *  bỏ mọi sự kiện / audio đến muộn của phiên đó. */
esp_err_t voice_backend_cancel(const char *reason);

/** Đang có lượt (chờ ready, đang thu, chờ server, đang phát hoặc đang hủy). */
bool voice_backend_is_busy(void);

/** Chờ lượt hiện tại kết thúc hẳn (vd session_end sau cancel). Hết giờ thì tự
 *  coi như đã kết thúc để lượt mới không bị kẹt, trả ESP_ERR_TIMEOUT. */
esp_err_t voice_backend_wait_idle(uint32_t timeout_ms);

/** true khi đang phát đoạn mà wake word KHÔNG được ngắt lời (vd câu báo chờ
 *  "Vika đang tìm kiếm..." của server - chính nó chứa chữ "Vika"). */
bool voice_backend_suppress_wake(void);

/** Tên backend đang được biên dịch, để in log. */
const char *voice_backend_name(void);

#ifdef __cplusplus
}
#endif
