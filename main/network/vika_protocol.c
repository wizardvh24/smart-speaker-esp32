#include "vika_protocol.h"

#include <stdio.h>
#include <string.h>

#include "esp_random.h"
#include "esp_log.h"
#include "cJSON.h"

static const char *TAG = "vika_proto";

void vika_uuid4(char out[VIKA_UUID_LEN])
{
    uint8_t b[16];
    for (int i = 0; i < 16; i += 4) {
        uint32_t r = esp_random();
        b[i + 0] = (uint8_t)(r      );
        b[i + 1] = (uint8_t)(r >>  8);
        b[i + 2] = (uint8_t)(r >> 16);
        b[i + 3] = (uint8_t)(r >> 24);
    }

    /* Phien ban 4 va variant RFC 4122 (8, 9, a hoac b) */
    b[6] = (uint8_t)((b[6] & 0x0F) | 0x40);
    b[8] = (uint8_t)((b[8] & 0x3F) | 0x80);

    snprintf(out, VIKA_UUID_LEN,
             "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             b[0], b[1], b[2],  b[3],  b[4],  b[5],  b[6],  b[7],
             b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
}

int vika_pack_audio_frame(uint8_t *out, size_t out_cap,
                          const char *session_id, uint32_t stream_id,
                          uint32_t seq, uint32_t sample_start,
                          const uint8_t *pcm, size_t pcm_bytes)
{
    if (out == NULL || session_id == NULL || pcm == NULL) {
        return -1;
    }
    if (pcm_bytes == 0 || (pcm_bytes & 1U) != 0) {
        /* Phai la so chan byte: do dai payload bat buoc bang sample_count * 2 */
        return -1;
    }
    if (pcm_bytes > VIKA_MAX_FRAME_PCM_BYTES) {
        return -1;
    }
    if (out_cap < 4) {
        return -1;
    }

    const uint32_t sample_count = (uint32_t)(pcm_bytes / 2);

    /* JSON duoc ghi thang vao vi tri cuoi cung cua no: ngay sau 4 byte do dai. */
    int json_len = snprintf((char *)out + 4, out_cap - 4,
                            "{\"v\":%d,\"session_id\":\"%s\",\"stream_id\":%u,"
                            "\"seq\":%u,\"sample_start\":%u,\"sample_count\":%u}",
                            VIKA_PROTO_VERSION, session_id,
                            (unsigned)stream_id, (unsigned)seq,
                            (unsigned)sample_start, (unsigned)sample_count);

    if (json_len < VIKA_MIN_JSON_HEADER_BYTES || json_len > VIKA_MAX_JSON_HEADER_BYTES) {
        return -1;
    }
    if ((size_t)json_len >= out_cap - 4) {
        return -1;  /* snprintf da cat bot */
    }

    const size_t total = 4u + (size_t)json_len + pcm_bytes;
    if (total > out_cap || total > VIKA_MAX_MESSAGE_BYTES) {
        return -1;
    }

    /* 4 byte do dai JSON, BIG-endian */
    out[0] = (uint8_t)((uint32_t)json_len >> 24);
    out[1] = (uint8_t)((uint32_t)json_len >> 16);
    out[2] = (uint8_t)((uint32_t)json_len >>  8);
    out[3] = (uint8_t)((uint32_t)json_len      );

    memcpy(out + 4 + json_len, pcm, pcm_bytes);

    return (int)total;
}

esp_err_t vika_unpack_audio_frame(const uint8_t *in, size_t len,
                                  vika_frame_hdr_t *hdr,
                                  const uint8_t **pcm, size_t *pcm_bytes)
{
    if (in == NULL || hdr == NULL || pcm == NULL || pcm_bytes == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (len < 5) {
        return ESP_ERR_INVALID_SIZE;
    }

    const uint32_t json_len = ((uint32_t)in[0] << 24) | ((uint32_t)in[1] << 16) |
                              ((uint32_t)in[2] <<  8) | ((uint32_t)in[3]);

    if (json_len < VIKA_MIN_JSON_HEADER_BYTES || json_len > VIKA_MAX_JSON_HEADER_BYTES) {
        ESP_LOGW(TAG, "Do dai JSON header khong hop le: %u", (unsigned)json_len);
        return ESP_ERR_INVALID_SIZE;
    }
    if ((size_t)json_len + 4u > len) {
        ESP_LOGW(TAG, "JSON header (%u) vuot qua frame (%u)", (unsigned)json_len, (unsigned)len);
        return ESP_ERR_INVALID_SIZE;
    }

    cJSON *root = cJSON_ParseWithLength((const char *)in + 4, json_len);
    if (root == NULL) {
        ESP_LOGW(TAG, "Khong parse duoc JSON header cua frame");
        return ESP_ERR_INVALID_RESPONSE;
    }

    memset(hdr, 0, sizeof(*hdr));

    const cJSON *sid  = cJSON_GetObjectItemCaseSensitive(root, "session_id");
    const cJSON *strm = cJSON_GetObjectItemCaseSensitive(root, "stream_id");
    const cJSON *seq  = cJSON_GetObjectItemCaseSensitive(root, "seq");
    const cJSON *sst  = cJSON_GetObjectItemCaseSensitive(root, "sample_start");
    const cJSON *scn  = cJSON_GetObjectItemCaseSensitive(root, "sample_count");

    if (!cJSON_IsNumber(strm) || !cJSON_IsNumber(seq) ||
        !cJSON_IsNumber(sst)  || !cJSON_IsNumber(scn)) {
        cJSON_Delete(root);
        ESP_LOGW(TAG, "Frame header thieu truong bat buoc");
        return ESP_ERR_INVALID_RESPONSE;
    }

    if (cJSON_IsString(sid) && sid->valuestring != NULL) {
        strlcpy(hdr->session_id, sid->valuestring, sizeof(hdr->session_id));
    }
    hdr->stream_id    = (uint32_t)strm->valuedouble;
    hdr->seq          = (uint32_t)seq->valuedouble;
    hdr->sample_start = (uint32_t)sst->valuedouble;
    hdr->sample_count = (uint32_t)scn->valuedouble;

    cJSON_Delete(root);

    *pcm       = in + 4 + json_len;
    *pcm_bytes = len - 4u - (size_t)json_len;

    if (*pcm_bytes != (size_t)hdr->sample_count * 2u) {
        ESP_LOGW(TAG, "Do dai PCM %u khong khop sample_count %u (can %u byte)",
                 (unsigned)*pcm_bytes, (unsigned)hdr->sample_count,
                 (unsigned)(hdr->sample_count * 2u));
        return ESP_ERR_INVALID_SIZE;
    }

    return ESP_OK;
}
