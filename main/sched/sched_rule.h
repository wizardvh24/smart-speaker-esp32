#pragma once

/*
 * Luat lich (document/schedule_protocol.md muc 3) - module thuan, khong phu
 * thuoc phan cung: parse + kiem tra luat, tinh lan den han ke tiep.
 *
 * Moi thoi diem tinh bang "phut dia phuong ke tu 1970-01-01 00:00 dia phuong"
 * (local minute). Doi sang UTC: local_min - utc_offset_min.
 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SR_MAX_TIMES   8
#define SR_NO_DAY      INT32_MIN
#define SR_NONE        (-1LL)

typedef enum {
    SR_ONCE = 0,
    SR_DAILY,
    SR_WEEKLY,
    SR_MONTHLY,
    SR_MONTHLY_NTH,
    SR_YEARLY,
    SR_INTERVAL,
} sr_repeat_t;

typedef struct {
    uint8_t  repeat;             /* sr_repeat_t */
    uint8_t  n_times;
    uint16_t times[SR_MAX_TIMES];/* phut trong ngay, tang dan, khong trung */
    int32_t  date;               /* once: so ngay ke tu 1970-01-01 */
    uint8_t  weekdays;           /* bit 1..7 (1 = thu 2) */
    uint32_t mdays_pos;          /* bit d = ngay d (1..31) */
    uint32_t mdays_neg;          /* bit k-1 = ngay thu k tu cuoi thang (k = 1..31) */
    uint8_t  month;              /* yearly: 1..12 */
    int8_t   nth;                /* monthly_nth: 1..5 hoac -1 */
    uint16_t every_min;          /* interval */
    uint16_t win_start, win_end; /* interval: phut trong ngay, [start, end) - end <= 1440 */
    int32_t  start_day;          /* SR_NO_DAY = khong gioi han */
    int32_t  until_day;          /* SR_NO_DAY = khong gioi han */
    uint32_t count;              /* 0 = khong gioi han (1..2147483647) */
    int16_t  utc_offset_min;
} sched_rule_t;

/** Parse + kiem tra. Loi thi *err = ma loi giao thuc ("invalid_rule", "unsupported_tz"). */
bool sched_rule_parse(const cJSON *rule, sched_rule_t *out, const char **err);

/** Lan den han dau tien > after_local_min, ton trong start/until (KHONG tinh count).
 *  SR_NONE neu khong con lan nao. */
int64_t sched_rule_next(const sched_rule_t *r, int64_t after_local_min);

/* Tien ich lich */
int64_t sched_days_from_civil(int y, int m, int d);
void    sched_civil_from_days(int64_t z, int *y, int *m, int *d);
/** "YYYY-MM-DD" -> so ngay; false neu sai dinh dang / ngay khong ton tai. */
bool    sched_parse_date(const char *s, int32_t *day);
/** local minute -> "YYYY-MM-DDTHH:MM:00+07:00". */
void    sched_format_local(int64_t local_min, int16_t utc_offset_min, char *buf, size_t cap);
/** Thoi diem ISO-8601 bat ky -> local minute theo offset. SR_NONE neu sai. */
int64_t sched_parse_iso_local(const char *s, int16_t utc_offset_min);

/** Tu kiem tra cac ca kho (cuoi thang, 31/2, nam nhuan, nth, interval qua dem...).
 *  Tra ve so ca SAI (0 = dat). In log tung ca sai. */
int sched_rule_selftest(void);

#ifdef __cplusplus
}
#endif
