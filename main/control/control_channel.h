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

#include <stdbool.h>
#include <stddef.h>
#include "cJSON.h"

/* --- Cho module lap lich (chi goi tu control_task) --- */

/** Da nhan hub_ready (co connection_id). */
bool control_channel_ready(void);

/** Them connection_id/boot_id, gui, giai phong msg. -1 neu chua san sang. */
int control_channel_send(cJSON *msg);

/**
 * Chay mot action device_command cua lich: kiem dich trong danh muc + gia tri,
 * gui qua gateway nhu mot lenh VIKA. Tra "succeeded" hoac "failed" (+ err).
 */
const char *control_exec_scheduled_command(const cJSON *action, char *err, size_t err_cap);

#ifdef __cplusplus
}
#endif
