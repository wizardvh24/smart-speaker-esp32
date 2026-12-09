#pragma once

/* Tien ich nho dung chung cho module lap lich: UUID dang chuoi <-> 16 byte
 * (luu nhi phan de tiet kiem SRAM trong bang chi muc). */

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>

static inline int sched_hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)tolower((unsigned char)c);
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/** "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx" (hoac 32 hex) -> 16 byte. */
static inline bool sched_uuid_parse(const char *s, uint8_t out[16])
{
    int n = 0;
    for (const char *p = s; p && *p; p++) {
        if (*p == '-') continue;
        const int hi = sched_hexval(*p);
        const int lo = p[1] ? sched_hexval(p[1]) : -1;
        if (hi < 0 || lo < 0 || n >= 16) return false;
        out[n++] = (uint8_t)((hi << 4) | lo);
        p++;
    }
    return n == 16;
}

static inline void sched_uuid_format(const uint8_t u[16], char out[37])
{
    snprintf(out, 37, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7],
             u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
}

/** 64 ky tu hex -> 32 byte. */
static inline bool sched_hex32_parse(const char *s, uint8_t out[32])
{
    if (s == NULL || strlen(s) != 64) return false;
    for (int i = 0; i < 32; i++) {
        const int hi = sched_hexval(s[2 * i]), lo = sched_hexval(s[2 * i + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return true;
}

static inline bool sched_uuid_is_zero(const uint8_t u[16])
{
    for (int i = 0; i < 16; i++) if (u[i]) return false;
    return true;
}
