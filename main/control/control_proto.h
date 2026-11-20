#pragma once

/*
 * Kenh /v1/control cua VIKA - tien ich dung chung.
 *
 * Nguon: document/dieukhienthietbi.html (muc 2, 3, 5, 6, 9).
 * Cac ban tin chi duoc tai lieu NHAC TEN ma chua co mau day du (heartbeat,
 * command_ack, state_report) duoc dung trong control_channel.c theo cung khung
 * voi command_result; khi co docs/esp32-control.md cua team AI chi can sua o do.
 *
 * Board KHONG dung duoc PSRAM (treo khi truy cap qua cache voi IDF 6.0), nen
 * moi thu nam trong SRAM noi: khong giu buffer lon co dinh, chi cap phat dung
 * kich thuoc khi can roi giai phong ngay.
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CTL_PROTO_VERSION      1
#define CTL_MAX_MESSAGE_BYTES  8192   /* gioi han moi ban tin JSON cua VIKA */
#define CTL_UUID_LEN           37

/* ------------------------------------------------------------ bo nho */

/** Cap phat SRAM noi. Giai phong bang free(). */
void *ctl_alloc(size_t size);

/** Con du SRAM de cap phat them `need` byte ma van chua lai du phong cho
 *  WiFi / kenh thoai khong? */
bool ctl_mem_ok(size_t need);

/* ------------------------------------------------------------ dong ho */

/** Parse ISO-8601 ("2026-11-17T02:00:00+00:00", co the co ".123", "Z").
 *  @return ms tu epoch, hoac -1 neu sai dinh dang. */
int64_t ctl_parse_iso8601_ms(const char *s);

/** Dong bo dong ho theo server_time cua hub_ready. */
void ctl_time_sync(int64_t server_ms);

/** Gio server uoc tinh (ms tu epoch), -1 neu chua dong bo. */
int64_t ctl_time_now_ms(void);

/* ------------------------------------------------------------ JSON doc */

/** Chuoi cua mot truong, "" neu khong co / khong phai chuoi. */
const char *ctl_json_str(const cJSON *obj, const char *key);

/** Ban tin nho: tao object co san "v" va "type". */
cJSON *ctl_msg_new(const char *type);

/** Them connection_id + boot_id. */
void ctl_msg_add_ids(cJSON *msg, const char *connection_id, const char *boot_id);

/* ------------------------------------------------------------ JSON ghi
 * Ghi JSON thang ra chuoi, khong dung cay cJSON (cay cJSON cua 32 thiet bi
 * ton hang chuc KB). Chay hai luot: buf = NULL de dem do dai, roi cap phat
 * dung kich thuoc va ghi that. */

typedef struct {
    char  *buf;    /* NULL = chi dem */
    size_t cap;
    size_t len;    /* do dai da (hoac se) ghi, khong tinh NUL */
} jw_t;

void jw_raw(jw_t *w, const char *s);
void jw_str(jw_t *w, const char *s);            /* "..." co escape */
void jw_key(jw_t *w, const char *key);          /* "key": */
void jw_kv_str(jw_t *w, const char *key, const char *val, bool comma);
void jw_kv_int(jw_t *w, const char *key, long val, bool comma);

#ifdef __cplusplus
}
#endif
