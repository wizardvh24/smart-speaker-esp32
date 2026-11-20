#include "control_proto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "sdkconfig.h"

/* ------------------------------------------------------------ bo nho */

void *ctl_alloc(size_t size)
{
    return heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

bool ctl_mem_ok(size_t need)
{
    const size_t reserve = (size_t)CONFIG_DEVICE_CONTROL_RESERVE_KB * 1024;
    return heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >= need + reserve &&
           heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) >= need;
}

/* ------------------------------------------------------------ dong ho */

static volatile int64_t s_offset_ms = 0;
static volatile bool    s_synced    = false;

static int64_t uptime_ms(void)
{
    return esp_timer_get_time() / 1000;
}

/* So ngay tu 1970-01-01 (thuat toan days_from_civil cua H. Hinnant). */
static int64_t days_from_civil(int y, unsigned m, unsigned d)
{
    y -= (m <= 2);
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

static bool read_int(const char **p, int digits, int *out)
{
    int v = 0;
    for (int i = 0; i < digits; i++) {
        if (!isdigit((unsigned char)**p)) {
            return false;
        }
        v = v * 10 + (**p - '0');
        (*p)++;
    }
    *out = v;
    return true;
}

int64_t ctl_parse_iso8601_ms(const char *s)
{
    if (s == NULL) {
        return -1;
    }
    const char *p = s;
    int Y, M, D, h, m, sec;
    if (!read_int(&p, 4, &Y) || *p++ != '-' ||
        !read_int(&p, 2, &M) || *p++ != '-' ||
        !read_int(&p, 2, &D) || (*p != 'T' && *p != 't' && *p != ' ')) {
        return -1;
    }
    p++;
    if (!read_int(&p, 2, &h) || *p++ != ':' ||
        !read_int(&p, 2, &m) || *p++ != ':' ||
        !read_int(&p, 2, &sec)) {
        return -1;
    }
    if (M < 1 || M > 12 || D < 1 || D > 31 || h > 23 || m > 59 || sec > 60) {
        return -1;
    }

    int ms = 0;
    if (*p == '.') {
        p++;
        int scale = 100;
        while (isdigit((unsigned char)*p)) {
            ms += (*p - '0') * scale;
            scale /= 10;
            p++;
        }
    }

    int tz_min = 0;
    if (*p == 'Z' || *p == 'z') {
        p++;
    } else if (*p == '+' || *p == '-') {
        const int sign = (*p == '-') ? -1 : 1;
        p++;
        int th, tm = 0;
        if (!read_int(&p, 2, &th)) {
            return -1;
        }
        if (*p == ':') {
            p++;
        }
        if (isdigit((unsigned char)*p) && !read_int(&p, 2, &tm)) {
            return -1;
        }
        tz_min = sign * (th * 60 + tm);
    } else if (*p != 0) {
        return -1;
    }

    const int64_t days = days_from_civil(Y, (unsigned)M, (unsigned)D);
    int64_t secs = days * 86400 + h * 3600 + m * 60 + sec - (int64_t)tz_min * 60;
    return secs * 1000 + ms;
}

void ctl_time_sync(int64_t server_ms)
{
    if (server_ms <= 0) {
        return;
    }
    s_offset_ms = server_ms - uptime_ms();
    s_synced = true;
}

int64_t ctl_time_now_ms(void)
{
    return s_synced ? uptime_ms() + s_offset_ms : -1;
}

/* ------------------------------------------------------------ JSON doc */

const char *ctl_json_str(const cJSON *obj, const char *key)
{
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    return (cJSON_IsString(it) && it->valuestring != NULL) ? it->valuestring : "";
}

cJSON *ctl_msg_new(const char *type)
{
    cJSON *msg = cJSON_CreateObject();
    if (msg != NULL) {
        cJSON_AddNumberToObject(msg, "v", CTL_PROTO_VERSION);
        cJSON_AddStringToObject(msg, "type", type);
    }
    return msg;
}

void ctl_msg_add_ids(cJSON *msg, const char *connection_id, const char *boot_id)
{
    cJSON_AddStringToObject(msg, "connection_id", connection_id ? connection_id : "");
    cJSON_AddStringToObject(msg, "boot_id", boot_id ? boot_id : "");
}

/* ------------------------------------------------------------ JSON ghi */

static void jw_put(jw_t *w, const char *s, size_t n)
{
    if (w->buf != NULL && w->len + n < w->cap) {
        memcpy(w->buf + w->len, s, n);
        w->buf[w->len + n] = 0;
    }
    w->len += n;   /* luon dem, ke ca khi khong ghi: luot 1 dung de do kich thuoc */
}

void jw_raw(jw_t *w, const char *s)
{
    jw_put(w, s, strlen(s));
}

void jw_str(jw_t *w, const char *s)
{
    jw_put(w, "\"", 1);
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++) {
        char esc[8];
        switch (*p) {
        case '"':  jw_put(w, "\\\"", 2); break;
        case '\\': jw_put(w, "\\\\", 2); break;
        case '\n': jw_put(w, "\\n", 2);  break;
        case '\r': jw_put(w, "\\r", 2);  break;
        case '\t': jw_put(w, "\\t", 2);  break;
        default:
            if (*p < 0x20) {
                snprintf(esc, sizeof(esc), "\\u%04x", *p);
                jw_put(w, esc, 6);
            } else {
                jw_put(w, (const char *)p, 1);   /* UTF-8 giu nguyen */
            }
        }
    }
    jw_put(w, "\"", 1);
}

void jw_key(jw_t *w, const char *key)
{
    jw_str(w, key);
    jw_put(w, ":", 1);
}

void jw_kv_str(jw_t *w, const char *key, const char *val, bool comma)
{
    jw_key(w, key);
    jw_str(w, val);
    if (comma) {
        jw_put(w, ",", 1);
    }
}

void jw_kv_int(jw_t *w, const char *key, long val, bool comma)
{
    char num[24];
    snprintf(num, sizeof(num), "%ld", val);
    jw_key(w, key);
    jw_raw(w, num);
    if (comma) {
        jw_put(w, ",", 1);
    }
}
