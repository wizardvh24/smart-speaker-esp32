#pragma once

/*
 * Giao thuc ServerVika — dong/mo frame nhi phan va cac hang so gioi han.
 *
 * Frame nhi phan:
 *   [4 byte do dai JSON, BIG-endian][JSON UTF-8][PCM s16le, LITTLE-endian]
 *
 * Chi phan do dai la big-endian; PCM van little-endian nhu moi noi khac trong
 * firmware. Day la cho rat de sai va sai thi im lang.
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VIKA_PROTO_VERSION           1
#define VIKA_UUID_LEN                37      /* 36 ky tu + NUL */

/* Gioi han lay tu document/protocol.html */
#define VIKA_MAX_MESSAGE_BYTES       8192    /* text va binary */
#define VIKA_MAX_JSON_HEADER_BYTES   2048
#define VIKA_MIN_JSON_HEADER_BYTES   1
#define VIKA_MAX_FRAME_SAMPLES       1280    /* 80 ms @ 16 kHz */
#define VIKA_MAX_FRAME_PCM_BYTES     (VIKA_MAX_FRAME_SAMPLES * 2)
#define VIKA_MAX_INPUT_SAMPLES       265600  /* 16,6 s cho ca luot */
#define VIKA_MAX_PREROLL_SAMPLES     25600   /* 1,6 s */

#define VIKA_STREAM_INPUT            1       /* mic -> server */
#define VIKA_STREAM_OUTPUT           2       /* server -> loa */

typedef struct {
    char     session_id[VIKA_UUID_LEN];
    uint32_t stream_id;
    uint32_t seq;
    uint32_t sample_start;
    uint32_t sample_count;
} vika_frame_hdr_t;

/**
 * @brief Sinh UUID v4 dang chuoi 36 ky tu + NUL, nguon tu esp_random().
 */
void vika_uuid4(char out[VIKA_UUID_LEN]);

/**
 * @brief Dong mot frame audio.
 *
 * @return Tong so byte da ghi vao out, hoac so am neu loi (tham so xau / out qua nho).
 */
int vika_pack_audio_frame(uint8_t *out, size_t out_cap,
                          const char *session_id, uint32_t stream_id,
                          uint32_t seq, uint32_t sample_start,
                          const uint8_t *pcm, size_t pcm_bytes);

/**
 * @brief Mo mot frame audio nhan duoc.
 *
 * @param hdr       Nhan cac truong header.
 * @param pcm       Nhan con tro toi PCM (tro vao chinh buffer in, khong copy).
 * @param pcm_bytes Nhan so byte PCM.
 * @return ESP_OK neu frame hop le va do dai payload dung sample_count * 2.
 */
esp_err_t vika_unpack_audio_frame(const uint8_t *in, size_t len,
                                  vika_frame_hdr_t *hdr,
                                  const uint8_t **pcm, size_t *pcm_bytes);

#ifdef __cplusplus
}
#endif
