/* JSON chuan tac + SHA-256 - xem sched_canon.h. */

#include "sched_canon.h"
#include "control_proto.h"   /* ctl_alloc */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "psa/crypto.h"

#define MAX_KEYS 32

typedef struct {
    char  *buf;
    size_t cap;
    size_t len;
    bool   bad;
} cw_t;

static void put(cw_t *w, const char *s, size_t n)
{
    if (w->buf && w->len + n < w->cap) {
        memcpy(w->buf + w->len, s, n);
    } else if (w->buf) {
        w->bad = true;
    }
    w->len += n;
}

static void put_str(cw_t *w, const char *s)
{
    put(w, "\"", 1);
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        char esc[8];
        switch (*p) {
        case '"':  put(w, "\\\"", 2); break;
        case '\\': put(w, "\\\\", 2); break;
        case '\n': put(w, "\\n", 2); break;
        case '\r': put(w, "\\r", 2); break;
        case '\t': put(w, "\\t", 2); break;
        case '\b': put(w, "\\b", 2); break;
        case '\f': put(w, "\\f", 2); break;
        default:
            if (*p < 0x20 || *p == 0x7f) {
                /* Python chi escape < 0x20; 0x7f giu nguyen */
                if (*p == 0x7f) { put(w, (const char *)p, 1); break; }
                snprintf(esc, sizeof(esc), "\\u%04x", *p);
                put(w, esc, 6);
            } else {
                put(w, (const char *)p, 1);   /* UTF-8 giu nguyen byte */
            }
        }
    }
    put(w, "\"", 1);
}

static int key_cmp(const void *a, const void *b)
{
    const cJSON *x = *(const cJSON *const *)a, *y = *(const cJSON *const *)b;
    return strcmp(x->string, y->string);   /* thu tu byte UTF-8 = thu tu code point */
}

static void put_value(cw_t *w, const cJSON *j, int depth)
{
    if (depth > 16) { w->bad = true; return; }
    if (cJSON_IsNull(j)) {
        put(w, "null", 4);
    } else if (cJSON_IsTrue(j)) {
        put(w, "true", 4);
    } else if (cJSON_IsFalse(j)) {
        put(w, "false", 5);
    } else if (cJSON_IsNumber(j)) {
        const double d = j->valuedouble;
        if (d != d || d > 9007199254740991.0 || d < -9007199254740991.0 ||
            d != (double)(int64_t)d) {
            w->bad = true;   /* chi so nguyen trong dai an toan */
            return;
        }
        char nb[24];
        const int n = snprintf(nb, sizeof(nb), "%lld", (long long)d);
        put(w, nb, (size_t)n);
    } else if (cJSON_IsString(j)) {
        put_str(w, j->valuestring ? j->valuestring : "");
    } else if (cJSON_IsArray(j)) {
        put(w, "[", 1);
        bool first = true;
        const cJSON *c;
        cJSON_ArrayForEach(c, j) {
            if (!first) put(w, ",", 1);
            first = false;
            put_value(w, c, depth + 1);
        }
        put(w, "]", 1);
    } else if (cJSON_IsObject(j)) {
        const cJSON *keys[MAX_KEYS];
        int n = 0;
        const cJSON *c;
        cJSON_ArrayForEach(c, j) {
            if (n == MAX_KEYS || c->string == NULL) { w->bad = true; return; }
            keys[n++] = c;
        }
        qsort(keys, (size_t)n, sizeof(keys[0]), key_cmp);
        put(w, "{", 1);
        for (int i = 0; i < n; i++) {
            if (i > 0 && strcmp(keys[i - 1]->string, keys[i]->string) == 0) {
                w->bad = true;   /* khoa trung */
                return;
            }
            if (i) put(w, ",", 1);
            put_str(w, keys[i]->string);
            put(w, ":", 1);
            put_value(w, keys[i], depth + 1);
        }
        put(w, "}", 1);
    } else {
        w->bad = true;
    }
}

int sched_canon(const cJSON *j, char *buf, size_t cap)
{
    cw_t w = { .buf = buf, .cap = cap };
    put_value(&w, j, 0);
    if (w.bad) return -1;
    if (buf && cap) buf[w.len < cap ? w.len : cap - 1] = 0;
    return (int)w.len;
}

char *sched_canon_alloc(const cJSON *j, size_t *len)
{
    const int n = sched_canon(j, NULL, 0);
    if (n < 0) return NULL;
    char *buf = ctl_alloc((size_t)n + 1);
    if (buf == NULL) return NULL;
    if (sched_canon(j, buf, (size_t)n + 1) != n) {
        free(buf);
        return NULL;
    }
    if (len) *len = (size_t)n;
    return buf;
}

bool sched_sha256_hex(const void *data, size_t len, char out[65])
{
    uint8_t h[32];
    size_t hl = 0;
    if (psa_crypto_init() != PSA_SUCCESS ||
        psa_hash_compute(PSA_ALG_SHA_256, data, len, h, sizeof(h), &hl) != PSA_SUCCESS || hl != 32) {
        out[0] = 0;
        return false;
    }
    for (int i = 0; i < 32; i++) snprintf(out + 2 * i, 3, "%02x", h[i]);
    return true;
}
