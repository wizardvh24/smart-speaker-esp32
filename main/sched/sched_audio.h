#pragma once

/*
 * Luu tru va phat cau nhac cua lich (document/schedule_protocol.md muc 6).
 *
 * Phan vung "sched_audio": 34 o x 132 KB = 4 KB header + 128 KiB du lieu WAV.
 * Header (magic, asset id, kich thuoc, sha256, CRC) chi duoc ghi SAU khi du lieu
 * da du va dung sha256 -> mat dien giua chung thi o do coi nhu trong.
 * 32 o cho asset dang dung + 2 o tam de thay file ke ca khi da day.
 */

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SA_SLOTS          34
#define SA_MAX_BYTES      131072u   /* 128 KiB, tinh ca header WAV */

typedef enum {
    SA_DL_DONE = 0,      /* da tai du, dung sha256, WAV hop le - san sang phat */
    SA_DL_PAUSED,        /* dung giua chung (thiet bi ban / mat mang) - goi lai de tai tiep */
    SA_DL_FAILED,        /* loi han (xem *err) */
} sa_dl_result_t;

typedef enum {
    SA_PLAY_OK = 0,
    SA_PLAY_INTERRUPTED, /* bi ngat (wake word / audio_output_abort) */
    SA_PLAY_MISSING,     /* khong co file / file hong */
    SA_PLAY_BUSY,        /* loa dang ban */
} sa_play_result_t;

/** Tim phan vung, quet header cac o. */
esp_err_t sched_audio_init(void);

bool sched_audio_has(const uint8_t asset[16]);

/**
 * Tai (hoac tai tiep) mot asset. Chi goi khi thiet bi ranh; should_pause() duoc
 * hoi giua moi khoi 1 KB - tra true thi dung lai, lan goi sau tai tiep bang Range.
 * is_referenced(): de chon o trong (o dang chua asset con dung thi khong ghi de).
 */
sa_dl_result_t sched_audio_download(const uint8_t asset[16], const char *url, uint32_t bytes,
                                    const uint8_t sha256[32], bool (*should_pause)(void),
                                    bool (*is_referenced)(const uint8_t asset[16]),
                                    const char **err);

/** Bo tien trinh tai dang do cua asset nay (vd lich bi xoa). */
void sched_audio_cancel_download(const uint8_t asset[16]);

/** Phat chan cho toi khi xong / bi ngat. */
sa_play_result_t sched_audio_play(const uint8_t asset[16]);

#ifdef __cplusplus
}
#endif
