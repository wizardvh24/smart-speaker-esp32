#pragma once

/*
 * Lap lich - phia speaker, profile "schedule-recurrence-1" cua server VIKA
 * (document/Huong dan lap lich VIKA - ESP32.html).
 *
 * Chay hoan toan trong task cua kenh dieu khien (control_channel.c), khong them
 * task moi: control_task goi scheduler_handle_message() cho moi ban tin
 * "schedule_*", scheduler_on_ready() khi nhan hub_ready (da co gio chuan), va
 * scheduler_tick() moi vong lap (~1 s).
 */

#include <stdbool.h>
#include "esp_err.h"
#include "cJSON.h"
#include "control_proto.h"   /* jw_t */

#ifdef __cplusplus
extern "C" {
#endif

/** Mo phan vung, nap lich da luu. Loi thi tinh nang tu tat (chi log). */
esp_err_t scheduler_init(void);

/** true neu type la ban tin lich (schedule_*) - control_channel chuyen sang day. */
bool scheduler_owns(const char *type);

void scheduler_handle_message(const cJSON *msg, const char *type);

/** Ghi `"scheduling":{...},` vao hub_hello (khong ghi gi neu lap lich tat). */
void scheduler_write_hello(jw_t *w);

/** Vua co hub_ready: kiem profile server chon, gui cac schedule_fired con ton. */
void scheduler_on_ready(const cJSON *ready);

/** Moi vong lap cua control_task. */
void scheduler_tick(void);

#ifdef __cplusplus
}
#endif
