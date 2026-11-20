#pragma once

/*
 * Kenh dieu khien VIKA (/v1/control) - speaker dong vai "hub ESP".
 *
 *   speaker -> hub_hello (danh muc)      server -> hub_ready
 *   speaker -> heartbeat moi 15 s
 *   server  -> command                   speaker -> command_ack, command_result
 *   server  -> catalogue_request         speaker -> catalogue / catalogue_error
 *   speaker -> state_report (khi gateway bao trang thai doi)
 *
 * Doc lap hoan toan voi kenh thoai: task, socket, buffer rieng. Server chua co
 * /v1/control (404/401/503) thi chi log mot lan va thu lai thua dan.
 */

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Goi SAU voice_backend_start(). Loi chi log, khong anh huong kenh thoai. */
esp_err_t control_channel_start(void);

#ifdef __cplusplus
}
#endif
