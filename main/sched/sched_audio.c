/* Luu / tai / phat cau nhac cua lich - xem sched_audio.h. */

#include "sched_audio.h"
#include "sched_util.h"
#include "control_proto.h"     /* ctl_alloc, ctl_mem_ok */
#include "vika_credentials.h"
#include "audio_output.h"

#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_http_client.h"
#include "esp_rom_crc.h"
#include "psa/crypto.h"

static const char *TAG = "sched_audio";

#define SLOT_SIZE      0x21000u          /* 132 KB */
#define HDR_SIZE       0x1000u           /* 4 KB: 1 sector header */
#define SECTOR         0x1000u
#define HDR_MAGIC      0x44554153u       /* "SAUD" */
#define IO_CHUNK       1024

typedef struct {
    uint32_t magic;
    uint8_t  asset[16];
    uint32_t bytes;
    uint8_t  sha256[32];
    uint32_t crc;                        /* crc32 cac truong truoc */
} slot_hdr_t;

typedef struct {
    uint8_t  asset[16];
    uint32_t bytes;
    bool     valid;
} slot_t;

static const esp_partition_t *s_part;
static slot_t s_slots[SA_SLOTS];

/* Tien trinh tai dang do (chi mot file mot luc) */
static struct {
    bool     active;
    uint8_t  asset[16];
    int      slot;
    uint32_t offset;       /* so byte da ghi */
    uint32_t erased_upto;  /* so byte du lieu da xoa san (boi so SECTOR) */
} s_dl;

/* ------------------------------------------------------------ o luu */

static uint32_t slot_base(int i)  { return (uint32_t)i * SLOT_SIZE; }
static uint32_t slot_data(int i)  { return slot_base(i) + HDR_SIZE; }

static uint32_t hdr_crc(const slot_hdr_t *h)
{
    return esp_rom_crc32_le(0, (const uint8_t *)h, offsetof(slot_hdr_t, crc));
}

esp_err_t sched_audio_init(void)
{
    s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "sched_audio");
    if (s_part == NULL || s_part->size < SA_SLOTS * SLOT_SIZE) {
        ESP_LOGE(TAG, "Khong co phan vung sched_audio du lon - kiem tra partitions.csv va flash lai bang partition table");
        return ESP_ERR_NOT_FOUND;
    }
    int n = 0;
    for (int i = 0; i < SA_SLOTS; i++) {
        slot_hdr_t h;
        memset(&s_slots[i], 0, sizeof(s_slots[i]));
        if (esp_partition_read(s_part, slot_base(i), &h, sizeof(h)) == ESP_OK &&
            h.magic == HDR_MAGIC && h.crc == hdr_crc(&h) && h.bytes <= SA_MAX_BYTES) {
            memcpy(s_slots[i].asset, h.asset, 16);
            s_slots[i].bytes = h.bytes;
            s_slots[i].valid = true;
            n++;
        }
    }
    ESP_LOGI(TAG, "sched_audio: %d/%d o co cau nhac", n, SA_SLOTS);
    return ESP_OK;
}

static int find_slot(const uint8_t asset[16])
{
    for (int i = 0; i < SA_SLOTS; i++) {
        if (s_slots[i].valid && memcmp(s_slots[i].asset, asset, 16) == 0) return i;
    }
    return -1;
}

bool sched_audio_has(const uint8_t asset[16])
{
    return s_part != NULL && find_slot(asset) >= 0;
}

/* O trong: chua hop le, hoac hop le nhung asset khong con lich nao dung. */
static int alloc_slot(bool (*is_referenced)(const uint8_t asset[16]))
{
    for (int i = 0; i < SA_SLOTS; i++) {
        if (!s_slots[i].valid) return i;
    }
    for (int i = 0; i < SA_SLOTS; i++) {
        if (!is_referenced(s_slots[i].asset)) return i;
    }
    return -1;
}

void sched_audio_cancel_download(const uint8_t asset[16])
{
    if (s_dl.active && memcmp(s_dl.asset, asset, 16) == 0) {
        s_dl.active = false;
    }
}

/* ------------------------------------------------------------ WAV */

typedef struct {
    uint16_t tag;          /* 0x0001 PCM, 0x0011 IMA ADPCM */
    uint16_t channels;
    uint32_t rate;
    uint16_t block_align;
    uint16_t bits;
    uint32_t data_off;     /* tinh tu dau file */
    uint32_t data_len;
} wav_info_t;

static bool rd(int slot, uint32_t off, void *buf, size_t n)
{
    return esp_partition_read(s_part, slot_data(slot) + off, buf, n) == ESP_OK;
}

/* Duyet tung chunk RIFF, khong gia dinh header 44 byte. */
static bool wav_parse(int slot, uint32_t bytes, wav_info_t *w)
{
    uint8_t h[12];
    memset(w, 0, sizeof(*w));
    if (bytes < 12 || !rd(slot, 0, h, 12) || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) {
        return false;
    }
    bool have_fmt = false, have_data = false;
    uint32_t off = 12;
    while (off + 8 <= bytes && !(have_fmt && have_data)) {
        uint8_t ch[8];
        if (!rd(slot, off, ch, 8)) return false;
        const uint32_t len = ch[4] | (ch[5] << 8) | (ch[6] << 16) | ((uint32_t)ch[7] << 24);
        if (!memcmp(ch, "fmt ", 4)) {
            uint8_t f[16];
            if (len < 16 || !rd(slot, off + 8, f, 16)) return false;
            w->tag = f[0] | (f[1] << 8);
            w->channels = f[2] | (f[3] << 8);
            w->rate = f[4] | (f[5] << 8) | (f[6] << 16) | ((uint32_t)f[7] << 24);
            w->block_align = f[12] | (f[13] << 8);
            w->bits = f[14] | (f[15] << 8);
            have_fmt = true;
        } else if (!memcmp(ch, "data", 4)) {
            w->data_off = off + 8;
            w->data_len = (w->data_off + len <= bytes) ? len : bytes - w->data_off;
            have_data = true;
        }
        off += 8 + len + (len & 1);   /* chunk le duoc dem 1 byte */
    }
    if (!have_fmt || !have_data || w->channels != 1 || w->rate != 16000) return false;
    if (w->tag == 0x0001) return w->bits == 16;
    if (w->tag == 0x0011) return w->bits == 4 && w->block_align > 4 && w->block_align <= 2048;
    return false;
}

/* ------------------------------------------------------------ tai */

static char s_content_range[64];

static esp_err_t http_evt(esp_http_client_event_t *e)
{
    if (e->event_id == HTTP_EVENT_ON_HEADER && e->header_key &&
        strcasecmp(e->header_key, "Content-Range") == 0) {
        strlcpy(s_content_range, e->header_value, sizeof(s_content_range));
    }
    return ESP_OK;
}

static bool verify_sha(int slot, uint32_t bytes, const uint8_t want[32])
{
    if (psa_crypto_init() != PSA_SUCCESS) return false;
    psa_hash_operation_t op = PSA_HASH_OPERATION_INIT;
    if (psa_hash_setup(&op, PSA_ALG_SHA_256) != PSA_SUCCESS) return false;
    uint8_t buf[256];
    for (uint32_t off = 0; off < bytes; off += sizeof(buf)) {
        const uint32_t n = (bytes - off < sizeof(buf)) ? bytes - off : sizeof(buf);
        if (!rd(slot, off, buf, n) || psa_hash_update(&op, buf, n) != PSA_SUCCESS) {
            psa_hash_abort(&op);
            return false;
        }
    }
    uint8_t got[32];
    size_t got_len = 0;
    if (psa_hash_finish(&op, got, sizeof(got), &got_len) != PSA_SUCCESS || got_len != 32) return false;
    return memcmp(got, want, 32) == 0;
}

static bool commit_slot(int slot, const uint8_t asset[16], uint32_t bytes, const uint8_t sha[32])
{
    slot_hdr_t h = { .magic = HDR_MAGIC, .bytes = bytes };
    memcpy(h.asset, asset, 16);
    memcpy(h.sha256, sha, 32);
    h.crc = hdr_crc(&h);
    if (esp_partition_erase_range(s_part, slot_base(slot), HDR_SIZE) != ESP_OK ||
        esp_partition_write(s_part, slot_base(slot), &h, sizeof(h)) != ESP_OK) {
        return false;
    }
    memcpy(s_slots[slot].asset, asset, 16);
    s_slots[slot].bytes = bytes;
    s_slots[slot].valid = true;
    return true;
}

sa_dl_result_t sched_audio_download(const uint8_t asset[16], const char *url, uint32_t bytes,
                                    const uint8_t sha256[32], bool (*should_pause)(void),
                                    bool (*is_referenced)(const uint8_t asset[16]),
                                    const char **err)
{
    *err = NULL;
    if (s_part == NULL) { *err = "storage_full"; return SA_DL_FAILED; }
    if (bytes == 0 || bytes > SA_MAX_BYTES) { *err = "asset_too_large"; return SA_DL_FAILED; }
    if (sched_audio_has(asset)) return SA_DL_DONE;

    /* Bat dau moi hoac tiep tuc dung file dang tai */
    if (!s_dl.active || memcmp(s_dl.asset, asset, 16) != 0) {
        const int slot = alloc_slot(is_referenced);
        if (slot < 0) { *err = "storage_full"; return SA_DL_FAILED; }
        memset(&s_dl, 0, sizeof(s_dl));
        s_dl.active = true;
        memcpy(s_dl.asset, asset, 16);
        s_dl.slot = slot;
        /* O cu (neu co) bi ghi de: vo hieu header TRUOC khi ghi du lieu moi. */
        s_slots[slot].valid = false;
        if (esp_partition_erase_range(s_part, slot_base(slot), HDR_SIZE) != ESP_OK) {
            s_dl.active = false;
            *err = "download_failed";
            return SA_DL_FAILED;
        }
    }
    if (!ctl_mem_ok(10 * 1024)) {
        return SA_DL_PAUSED;   /* thieu SRAM: de lan sau */
    }

    static char auth[320];
    snprintf(auth, sizeof(auth), "Bearer %s", VIKA_DEVICE_TOKEN);
    const esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = 5000,
        .buffer_size = 1024,
        .buffer_size_tx = 512,
        .event_handler = http_evt,
        .disable_auto_redirect = true,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (c == NULL) return SA_DL_PAUSED;
    esp_http_client_set_header(c, "Authorization", auth);
    char range[32];
    if (s_dl.offset > 0) {
        snprintf(range, sizeof(range), "bytes=%u-", (unsigned)s_dl.offset);
        esp_http_client_set_header(c, "Range", range);
    }
    s_content_range[0] = 0;

    sa_dl_result_t res = SA_DL_PAUSED;
    char *buf = NULL;
    if (esp_http_client_open(c, 0) != ESP_OK) {
        ESP_LOGW(TAG, "Khong mo duoc %s", url);
        goto out;
    }
    const int64_t clen = esp_http_client_fetch_headers(c);
    const int status = esp_http_client_get_status_code(c);
    if (status == 401 || status == 403) { *err = "http_401"; res = SA_DL_FAILED; goto out; }
    if (status == 404) { *err = "http_404"; res = SA_DL_FAILED; goto out; }
    if (status == 416) { s_dl.offset = 0; s_dl.erased_upto = 0; goto out; }   /* lan sau tai lai tu dau */
    if (status == 200) {
        if (s_dl.offset > 0) {
            ESP_LOGW(TAG, "Server bo qua Range - tai lai tu dau");
            s_dl.offset = 0;
            s_dl.erased_upto = 0;
        }
        if (clen >= 0 && clen != (int64_t)bytes) {
            ESP_LOGE(TAG, "Content-Length %lld khac asset.bytes %u", (long long)clen, (unsigned)bytes);
            *err = "download_failed";
            res = SA_DL_FAILED;
            goto out;
        }
    } else if (status == 206) {
        unsigned start = 0, end = 0, total = 0;
        if (sscanf(s_content_range, "bytes %u-%u/%u", &start, &end, &total) != 3 ||
            start != s_dl.offset || total != bytes) {
            ESP_LOGW(TAG, "Content-Range '%s' khong khop (offset %u, tong %u) - tai lai tu dau",
                     s_content_range, (unsigned)s_dl.offset, (unsigned)bytes);
            s_dl.offset = 0;
            s_dl.erased_upto = 0;
            goto out;
        }
    } else {
        ESP_LOGW(TAG, "HTTP %d khi tai asset", status);
        goto out;
    }

    buf = ctl_alloc(IO_CHUNK);
    if (buf == NULL) goto out;
    while (s_dl.offset < bytes) {
        if (should_pause && should_pause()) {
            ESP_LOGI(TAG, "Tam dung tai o %u/%u byte (thiet bi ban)", (unsigned)s_dl.offset, (unsigned)bytes);
            goto out;
        }
        int want = (int)(bytes - s_dl.offset);
        if (want > IO_CHUNK) want = IO_CHUNK;
        const int n = esp_http_client_read(c, buf, want);
        if (n <= 0) {
            ESP_LOGW(TAG, "Dut ket noi o %u/%u byte", (unsigned)s_dl.offset, (unsigned)bytes);
            goto out;
        }
        /* Xoa truoc cac sector se ghi toi */
        while (s_dl.erased_upto < s_dl.offset + (uint32_t)n) {
            if (esp_partition_erase_range(s_part, slot_data(s_dl.slot) + s_dl.erased_upto, SECTOR) != ESP_OK) {
                goto out;
            }
            s_dl.erased_upto += SECTOR;
        }
        if (esp_partition_write(s_part, slot_data(s_dl.slot) + s_dl.offset, buf, (size_t)n) != ESP_OK) {
            goto out;
        }
        s_dl.offset += (uint32_t)n;
    }

    /* Du file: kiem sha256 + WAV, roi moi ghi header (mat dien truoc do = o trong) */
    if (!verify_sha(s_dl.slot, bytes, sha256)) {
        ESP_LOGE(TAG, "Sai sha256");
        s_dl.offset = 0;
        s_dl.erased_upto = 0;
        *err = "hash_mismatch";
        res = SA_DL_FAILED;
        goto out;
    }
    wav_info_t w;
    if (!wav_parse(s_dl.slot, bytes, &w)) {
        ESP_LOGE(TAG, "File khong phai WAV 16 kHz mono PCM16/IMA ADPCM");
        *err = "bad_wav";
        res = SA_DL_FAILED;
        s_dl.active = false;
        goto out;
    }
    if (!commit_slot(s_dl.slot, asset, bytes, sha256)) {
        goto out;
    }
    ESP_LOGI(TAG, "Da luu cau nhac (%u byte, %s) vao o %d", (unsigned)bytes,
             w.tag == 0x0011 ? "IMA ADPCM" : "PCM", s_dl.slot);
    s_dl.active = false;
    res = SA_DL_DONE;

out:
    free(buf);
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
    return res;
}

/* ------------------------------------------------------------ phat */

static const int16_t STEP[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66,
    73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408,
    449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630,
    9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};
static const int8_t IDX[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };

typedef struct {
    int16_t out[256];
    int     n;
    bool    aborted;
} pcm_sink_t;

static void sink_put(pcm_sink_t *s, int16_t v)
{
    s->out[s->n++] = v;
    if (s->n == (int)(sizeof(s->out) / sizeof(s->out[0]))) {
        if (!s->aborted && audio_output_pcm_stream_write(s->out, (size_t)s->n) != ESP_OK) {
            s->aborted = true;
        }
        s->n = 0;
    }
}

static void decode_nibble(int nib, int *pred, int *index, pcm_sink_t *s)
{
    const int step = STEP[*index];
    int diff = step >> 3;
    if (nib & 1) diff += step >> 2;
    if (nib & 2) diff += step >> 1;
    if (nib & 4) diff += step;
    *pred += (nib & 8) ? -diff : diff;
    if (*pred > 32767) *pred = 32767;
    if (*pred < -32768) *pred = -32768;
    *index += IDX[nib];
    if (*index < 0) *index = 0;
    if (*index > 88) *index = 88;
    sink_put(s, (int16_t)*pred);
}

sa_play_result_t sched_audio_play(const uint8_t asset[16])
{
    const int slot = (s_part != NULL) ? find_slot(asset) : -1;
    wav_info_t w;
    if (slot < 0 || !wav_parse(slot, s_slots[slot].bytes, &w)) {
        return SA_PLAY_MISSING;
    }
    if (audio_output_pcm_stream_begin() != ESP_OK) {
        return SA_PLAY_BUSY;
    }

    pcm_sink_t sink = { .n = 0, .aborted = false };
    uint8_t in[256];
    uint32_t pos = 0;
    const uint32_t end = w.data_len;

    if (w.tag == 0x0001) {
        while (pos < end && !sink.aborted) {
            uint32_t n = end - pos;
            if (n > sizeof(in)) n = sizeof(in);
            n &= ~1u;
            if (n == 0 || !rd(slot, w.data_off + pos, in, n)) break;
            for (uint32_t i = 0; i < n; i += 2) {
                sink_put(&sink, (int16_t)(in[i] | (in[i + 1] << 8)));
            }
            pos += n;
        }
    } else {
        /* IMA ADPCM (WAV, mono): moi block = 4 byte header (mau dau, index) + cac nibble,
         * byte thap truoc. Doc tung manh 256 byte de khong can buffer ca block. */
        while (pos + 4 <= end && !sink.aborted) {
            const uint32_t blk = (end - pos < w.block_align) ? end - pos : w.block_align;
            uint8_t hdr[4];
            if (!rd(slot, w.data_off + pos, hdr, 4)) break;
            int pred = (int16_t)(hdr[0] | (hdr[1] << 8));
            int index = hdr[2] > 88 ? 88 : hdr[2];
            sink_put(&sink, (int16_t)pred);
            uint32_t off = 4;
            while (off < blk && !sink.aborted) {
                uint32_t n = blk - off;
                if (n > sizeof(in)) n = sizeof(in);
                if (!rd(slot, w.data_off + pos + off, in, n)) { sink.aborted = true; break; }
                for (uint32_t i = 0; i < n; i++) {
                    decode_nibble(in[i] & 0x0F, &pred, &index, &sink);
                    decode_nibble(in[i] >> 4, &pred, &index, &sink);
                }
                off += n;
            }
            pos += blk;
        }
    }
    if (sink.n > 0 && !sink.aborted) {
        if (audio_output_pcm_stream_write(sink.out, (size_t)sink.n) != ESP_OK) sink.aborted = true;
    }
    const bool interrupted = (audio_output_pcm_stream_end() != ESP_OK) || sink.aborted;
    return interrupted ? SA_PLAY_INTERRUPTED : SA_PLAY_OK;
}
