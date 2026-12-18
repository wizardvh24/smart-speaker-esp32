#pragma once

/*
 * Chan doan uplink thoai (tam thoi, de doi chieu voi trace cua team server).
 *
 * Moi lan esp_websocket_client_send_bin() duoc ghi vao bo dem RAM (khong in),
 * kem trang thai TCP cua socket thoai ngay sau lan goi. Chi in ra log khi:
 *   - session_ready: gio that (UTC, theo dong ho server), session_id, IP:cong
 *     local cua socket thoai, RSSI;
 *   - lan gui CHAM dau tien (>= UPLINK_DIAG_SLOW_MS): snapshot TCP + RSSI + cac
 *     lan gui gan nhat;
 *   - gui loi / timeout hoac mat ket noi giua luot: toan bo bo dem + snapshot
 *     TCP cua moi socket toi server (gan nhan thoai / khac) + RSSI;
 *   - het luot: mot dong tong ket.
 * Khong doi timeout, cau hinh TCP/WiFi hay cach gom audio.
 */

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void uplink_diag_session_ready(const char *session_id);
void uplink_diag_send(uint32_t seq, uint32_t pcm_bytes, uint32_t frame_bytes,
                      int ret, int64_t t_start_us, int64_t t_end_us, uint32_t timeout_ms);
/** Mat ket noi / huy luot: in bo dem neu chua in. why: ly do ngan. */
void uplink_diag_abort(const char *why);
void uplink_diag_session_end(const char *status);

#ifdef __cplusplus
}
#endif
