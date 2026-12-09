#pragma once

/*
 * JSON chuan tac + SHA-256 theo huong dan lap lich cua server (muc 3.3):
 * khoa object sap theo byte, khong khoang trang, UTF-8 khong escape tieng Viet,
 * array giu thu tu, chi so nguyen. Tuong duong Python
 *   json.dumps(o, sort_keys=True, separators=(",", ":"), ensure_ascii=False)
 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Ghi JSON chuan tac vao buf (cap byte, co '\0'). Tra do dai can (khong tinh '\0');
 *  buf = NULL de chi dem. -1 neu gap so khong nguyen / kieu khong ho tro. */
int sched_canon(const cJSON *j, char *buf, size_t cap);

/** Cap phat + ghi JSON chuan tac. NULL neu loi. *len (tuy chon) = do dai. */
char *sched_canon_alloc(const cJSON *j, size_t *len);

/** SHA-256 -> 64 ky tu hex thuong (out[65]). */
bool sched_sha256_hex(const void *data, size_t len, char out[65]);

#ifdef __cplusplus
}
#endif
