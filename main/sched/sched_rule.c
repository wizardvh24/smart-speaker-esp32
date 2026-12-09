/* Luat lich - xem sched_rule.h va document/schedule_protocol.md muc 3. */

#include "sched_rule.h"
#include "control_proto.h"   /* ctl_parse_iso8601_ms */

#include <stdio.h>
#include <string.h>
#include "esp_log.h"

static const char *TAG = "sched_rule";

#define MIN_PER_DAY 1440
/* Du de tim lan ke cua luat yearly 29/2 (toi da 8 nam). */
#define SEARCH_DAYS 3100

/* ------------------------------------------------------------ lich */

int64_t sched_days_from_civil(int y, int m, int d)
{
    y -= (m <= 2);
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (unsigned)(m + (m > 2 ? -3 : 9)) + 2) / 5 + (unsigned)d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

void sched_civil_from_days(int64_t z, int *y, int *m, int *d)
{
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)((int64_t)yoe + era * 400 + (*m <= 2));
}

static int days_in_month(int y, int m)
{
    static const uint8_t dm[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m == 2) {
        const bool leap = (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
        return leap ? 29 : 28;
    }
    return dm[m - 1];
}

/* 1 = thu 2 ... 7 = chu nhat. 1970-01-01 la thu 5. */
static int iso_weekday(int64_t day)
{
    int64_t w = (day + 3) % 7;
    if (w < 0) w += 7;
    return (int)w + 1;
}

static int64_t floor_div(int64_t a, int64_t b)
{
    int64_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) q--;
    return q;
}

bool sched_parse_date(const char *s, int32_t *day)
{
    int y, m, d;
    char tail;
    if (s == NULL || sscanf(s, "%4d-%2d-%2d%c", &y, &m, &d, &tail) != 3 || strlen(s) != 10) {
        return false;
    }
    if (y < 2000 || y > 2200 || m < 1 || m > 12 || d < 1 || d > days_in_month(y, m)) {
        return false;
    }
    *day = (int32_t)sched_days_from_civil(y, m, d);
    return true;
}

void sched_format_local(int64_t local_min, int16_t off, char *buf, size_t cap)
{
    const int64_t day = floor_div(local_min, MIN_PER_DAY);
    const int mod = (int)(local_min - day * MIN_PER_DAY);
    int y, m, d;
    sched_civil_from_days(day, &y, &m, &d);
    const int aoff = off < 0 ? -off : off;
    snprintf(buf, cap, "%04d-%02d-%02dT%02d:%02d:00%c%02d:%02d", y, m, d, mod / 60, mod % 60,
             off < 0 ? '-' : '+', aoff / 60, aoff % 60);
}

int64_t sched_parse_iso_local(const char *s, int16_t off)
{
    const int64_t ms = ctl_parse_iso8601_ms(s);
    if (ms < 0) {
        return SR_NONE;
    }
    return floor_div(ms, 60000) + off;
}

/* ------------------------------------------------------------ parse */

static bool parse_hhmm(const char *s, uint16_t *out)
{
    if (s == NULL || strlen(s) != 5 || s[2] != ':') {
        return false;
    }
    int h, m;
    if (sscanf(s, "%2d:%2d", &h, &m) != 2 || h < 0 || h > 23 || m < 0 || m > 59) {
        return false;
    }
    *out = (uint16_t)(h * 60 + m);
    return true;
}

/* Cuoi window interval: HH:MM hoac "24:00" (het ngay). */
static bool parse_window_end(const char *s, uint16_t *out)
{
    if (s && strcmp(s, "24:00") == 0) {
        *out = MIN_PER_DAY;
        return true;
    }
    return parse_hhmm(s, out);
}

static bool opt_date(const cJSON *rule, const char *key, int32_t *out)
{
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(rule, key);
    *out = SR_NO_DAY;
    if (it == NULL || cJSON_IsNull(it)) {
        return true;
    }
    return cJSON_IsString(it) && sched_parse_date(it->valuestring, out);
}

static int get_int(const cJSON *rule, const char *key, int def)
{
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(rule, key);
    return cJSON_IsNumber(it) ? (int)it->valuedouble : def;
}

static bool parse_times(const cJSON *arr, sched_rule_t *r)
{
    if (!cJSON_IsArray(arr)) {
        return false;
    }
    const int n = cJSON_GetArraySize(arr);
    if (n < 1 || n > SR_MAX_TIMES) {
        return false;
    }
    r->n_times = 0;
    const cJSON *it;
    cJSON_ArrayForEach(it, arr) {
        uint16_t t;
        if (!cJSON_IsString(it) || !parse_hhmm(it->valuestring, &t)) {
            return false;
        }
        /* chen co thu tu, bo trung */
        int pos = r->n_times;
        bool dup = false;
        for (int i = 0; i < r->n_times; i++) {
            if (r->times[i] == t) { dup = true; break; }
            if (r->times[i] > t) { pos = i; break; }
        }
        if (dup) continue;
        memmove(&r->times[pos + 1], &r->times[pos], (size_t)(r->n_times - pos) * sizeof(uint16_t));
        r->times[pos] = t;
        r->n_times++;
    }
    return r->n_times > 0;
}

static bool parse_weekdays(const cJSON *arr, uint8_t *mask)
{
    *mask = 0;
    if (!cJSON_IsArray(arr) || cJSON_GetArraySize(arr) == 0) {
        return false;
    }
    const cJSON *it;
    cJSON_ArrayForEach(it, arr) {
        if (!cJSON_IsNumber(it)) return false;
        const int w = (int)it->valuedouble;
        if (w < 1 || w > 7) return false;
        *mask |= (uint8_t)(1u << w);
    }
    return true;
}

static bool parse_monthdays(const cJSON *arr, uint32_t *pos, uint32_t *neg)
{
    *pos = 0;
    *neg = 0;
    if (!cJSON_IsArray(arr) || cJSON_GetArraySize(arr) == 0) {
        return false;
    }
    const cJSON *it;
    cJSON_ArrayForEach(it, arr) {
        if (!cJSON_IsNumber(it)) return false;
        const int d = (int)it->valuedouble;
        if (d >= 1 && d <= 31) {
            *pos |= (1u << d);
        } else if (d <= -1 && d >= -31) {
            *neg |= (1u << (-d - 1));
        } else {
            return false;
        }
    }
    return true;
}

bool sched_rule_parse(const cJSON *rule, sched_rule_t *r, const char **err)
{
    memset(r, 0, sizeof(*r));
    *err = "invalid_rule";
    if (!cJSON_IsObject(rule)) {
        return false;
    }

    /* Mui gio: v1 chi Asia/Ho_Chi_Minh +420, cap khong khop thi tu choi. */
    const cJSON *tz = cJSON_GetObjectItemCaseSensitive(rule, "tz");
    const int off = get_int(rule, "utc_offset_min", -100000);
    if (!cJSON_IsString(tz) || strcmp(tz->valuestring, "Asia/Ho_Chi_Minh") != 0 || off != 420) {
        *err = "unsupported_tz";
        return false;
    }
    r->utc_offset_min = (int16_t)off;

    const cJSON *rep = cJSON_GetObjectItemCaseSensitive(rule, "repeat");
    if (!cJSON_IsString(rep)) {
        return false;
    }
    static const char *const names[] = { "once", "daily", "weekly", "monthly", "monthly_nth",
                                         "yearly", "interval" };
    int idx = -1;
    for (int i = 0; i < 7; i++) {
        if (strcmp(rep->valuestring, names[i]) == 0) idx = i;
    }
    if (idx < 0) {
        return false;
    }
    r->repeat = (uint8_t)idx;

    if (!opt_date(rule, "start", &r->start_day) || !opt_date(rule, "until", &r->until_day)) {
        return false;
    }
    if (r->start_day != SR_NO_DAY && r->until_day != SR_NO_DAY && r->until_day < r->start_day) {
        return false;
    }
    const cJSON *cnt = cJSON_GetObjectItemCaseSensitive(rule, "count");
    if (cnt != NULL && !cJSON_IsNull(cnt)) {
        if (!cJSON_IsNumber(cnt) || cnt->valuedouble < 1 || cnt->valuedouble > 2147483647.0 ||
            cnt->valuedouble != (double)(int64_t)cnt->valuedouble) return false;
        r->count = (uint32_t)cnt->valuedouble;
    }

    const cJSON *times = cJSON_GetObjectItemCaseSensitive(rule, "times");
    if (r->repeat != SR_INTERVAL && !parse_times(times, r)) {
        return false;
    }

    switch (r->repeat) {
    case SR_ONCE: {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(rule, "date");
        if (!cJSON_IsString(d) || !sched_parse_date(d->valuestring, &r->date)) return false;
        break;
    }
    case SR_DAILY:
        break;
    case SR_WEEKLY:
        if (!parse_weekdays(cJSON_GetObjectItemCaseSensitive(rule, "weekdays"), &r->weekdays)) return false;
        break;
    case SR_MONTHLY:
        if (!parse_monthdays(cJSON_GetObjectItemCaseSensitive(rule, "monthdays"),
                             &r->mdays_pos, &r->mdays_neg)) return false;
        break;
    case SR_MONTHLY_NTH: {
        if (!parse_weekdays(cJSON_GetObjectItemCaseSensitive(rule, "weekdays"), &r->weekdays)) return false;
        const int nth = get_int(rule, "nth", 0);
        if (!((nth >= 1 && nth <= 5) || nth == -1)) return false;
        r->nth = (int8_t)nth;
        break;
    }
    case SR_YEARLY: {
        const int mo = get_int(rule, "month", 0);
        if (mo < 1 || mo > 12) return false;
        r->month = (uint8_t)mo;
        if (!parse_monthdays(cJSON_GetObjectItemCaseSensitive(rule, "monthdays"),
                             &r->mdays_pos, &r->mdays_neg)) return false;
        break;
    }
    case SR_INTERVAL: {
        const int every = get_int(rule, "every_min", 0);
        if (every < 15 || every > 1440) return false;
        r->every_min = (uint16_t)every;
        const cJSON *w = cJSON_GetObjectItemCaseSensitive(rule, "window");
        if (!cJSON_IsArray(w) || cJSON_GetArraySize(w) != 2) return false;
        const cJSON *w0 = cJSON_GetArrayItem(w, 0), *w1 = cJSON_GetArrayItem(w, 1);
        if (!cJSON_IsString(w0) || !cJSON_IsString(w1) ||
            !parse_hhmm(w0->valuestring, &r->win_start) ||
            !parse_window_end(w1->valuestring, &r->win_end)) return false;
        /* Hop dong server: cuoi window loai tru, chua ho tro qua dem. */
        if (r->win_end <= r->win_start) return false;
        break;
    }
    default:
        return false;
    }
    *err = NULL;
    return true;
}

/* ------------------------------------------------------------ tinh lan ke */

static bool mday_match(const sched_rule_t *r, int dom, int dim)
{
    if (r->mdays_pos & (1u << dom)) {
        return true;
    }
    const int from_end = dim - dom + 1;   /* 1 = ngay cuoi thang */
    return from_end >= 1 && from_end <= 31 && (r->mdays_neg & (1u << (from_end - 1)));
}

static bool day_matches(const sched_rule_t *r, int64_t day)
{
    if (r->start_day != SR_NO_DAY && day < r->start_day) return false;
    if (r->until_day != SR_NO_DAY && day > r->until_day) return false;

    int y, m, d;
    switch (r->repeat) {
    case SR_ONCE:
        return day == r->date;
    case SR_DAILY:
    case SR_INTERVAL:
        return true;
    case SR_WEEKLY:
        return (r->weekdays & (1u << iso_weekday(day))) != 0;
    case SR_MONTHLY:
        sched_civil_from_days(day, &y, &m, &d);
        return mday_match(r, d, days_in_month(y, m));
    case SR_MONTHLY_NTH: {
        if (!(r->weekdays & (1u << iso_weekday(day)))) return false;
        sched_civil_from_days(day, &y, &m, &d);
        if (r->nth > 0) {
            return (d - 1) / 7 + 1 == r->nth;
        }
        return d + 7 > days_in_month(y, m);   /* lan cuoi cung trong thang */
    }
    case SR_YEARLY:
        sched_civil_from_days(day, &y, &m, &d);
        return m == r->month && mday_match(r, d, days_in_month(y, m));
    default:
        return false;
    }
}

int64_t sched_rule_next(const sched_rule_t *r, int64_t after)
{
    int64_t d = floor_div(after, MIN_PER_DAY);
    int64_t last = d + SEARCH_DAYS;
    if (r->repeat == SR_ONCE) {
        d = r->date;
        last = r->date;
    }
    if (r->start_day != SR_NO_DAY && d < r->start_day) d = r->start_day;
    if (r->until_day != SR_NO_DAY && last > r->until_day) last = r->until_day;

    for (; d <= last; d++) {
        if (!day_matches(r, d)) {
            continue;
        }
        const int64_t base = d * MIN_PER_DAY;
        if (r->repeat == SR_INTERVAL) {
            /* Neo lai tu dau window moi ngay, cuoi window loai tru. */
            const int span = r->win_end - r->win_start;
            for (int o = 0; o < span; o += r->every_min) {
                const int64_t t = base + r->win_start + o;
                if (t > after) return t;
            }
        } else {
            for (int i = 0; i < r->n_times; i++) {
                const int64_t t = base + r->times[i];
                if (t > after) return t;
            }
        }
    }
    return SR_NONE;
}

/* ------------------------------------------------------------ tu kiem tra */

typedef struct {
    const char *rule;      /* JSON, thieu tz/offset (tu them) */
    const char *after;     /* "YYYY-MM-DDTHH:MM" dia phuong */
    const char *expect;    /* nhu tren, hoac "none" */
} sr_case_t;

/* 25/11/2026 la thu 4. Cung bo ca nay nen duoc chay o phia server (Python). */
static const sr_case_t CASES[] = {
    { "{\"repeat\":\"once\",\"date\":\"2026-11-25\",\"times\":[\"11:00\"]}", "2026-11-25T10:00", "2026-11-25T11:00" },
    { "{\"repeat\":\"once\",\"date\":\"2026-11-25\",\"times\":[\"11:00\"]}", "2026-11-25T11:00", "none" },
    { "{\"repeat\":\"daily\",\"times\":[\"19:00\",\"07:00\"]}",               "2026-11-25T08:00", "2026-11-25T19:00" },
    { "{\"repeat\":\"weekly\",\"weekdays\":[1,5],\"times\":[\"11:00\"]}",      "2026-11-25T12:00", "2026-11-27T11:00" },
    { "{\"repeat\":\"weekly\",\"weekdays\":[1,5],\"times\":[\"11:00\"]}",      "2026-11-27T11:00", "2026-11-30T11:00" },
    { "{\"repeat\":\"monthly\",\"monthdays\":[31],\"times\":[\"08:00\"]}",     "2026-11-01T00:00", "2026-12-31T08:00" },
    { "{\"repeat\":\"monthly\",\"monthdays\":[-1],\"times\":[\"08:00\"]}",     "2027-02-01T00:00", "2027-02-28T08:00" },
    { "{\"repeat\":\"monthly\",\"monthdays\":[-1],\"times\":[\"08:00\"]}",     "2028-02-01T00:00", "2028-02-29T08:00" },
    { "{\"repeat\":\"yearly\",\"month\":2,\"monthdays\":[29],\"times\":[\"08:00\"]}", "2026-11-25T00:00", "2028-02-29T08:00" },
    { "{\"repeat\":\"monthly_nth\",\"nth\":1,\"weekdays\":[1],\"times\":[\"09:00\"]}", "2026-11-25T00:00", "2026-12-07T09:00" },
    { "{\"repeat\":\"monthly_nth\",\"nth\":-1,\"weekdays\":[7],\"times\":[\"09:00\"]}", "2026-11-25T00:00", "2026-11-29T09:00" },
    { "{\"repeat\":\"interval\",\"every_min\":120,\"window\":[\"08:00\",\"20:00\"]}", "2026-11-25T09:30", "2026-11-25T10:00" },
    { "{\"repeat\":\"interval\",\"every_min\":120,\"window\":[\"08:00\",\"20:00\"]}", "2026-11-25T20:00", "2026-11-26T08:00" },
    /* interval20 cua corpus server: 08:00, 08:20, 08:40 - khong co 09:00 (cuoi loai tru) */
    { "{\"repeat\":\"interval\",\"every_min\":20,\"window\":[\"08:00\",\"09:00\"]}", "2026-11-26T08:10", "2026-11-26T08:20" },
    { "{\"repeat\":\"interval\",\"every_min\":20,\"window\":[\"08:00\",\"09:00\"]}", "2026-11-26T08:40", "2026-11-27T08:00" },
    { "{\"repeat\":\"interval\",\"every_min\":60,\"window\":[\"22:00\",\"24:00\"]}", "2026-11-26T22:00", "2026-11-26T23:00" },
    { "{\"repeat\":\"monthly\",\"monthdays\":[-2],\"times\":[\"08:00\"]}",     "2026-11-01T00:00", "2026-11-29T08:00" },
    { "{\"repeat\":\"monthly_nth\",\"nth\":5,\"weekdays\":[1],\"times\":[\"08:00\"]}", "2026-11-26T00:00", "2026-11-30T08:00" },
    { "{\"repeat\":\"daily\",\"times\":[\"07:00\"],\"until\":\"2026-11-26\"}", "2026-11-26T08:00", "none" },
    { "{\"repeat\":\"daily\",\"times\":[\"07:00\"],\"start\":\"2026-12-01\"}", "2026-11-25T00:00", "2026-12-01T07:00" },
    { "{\"repeat\":\"weekly\",\"weekdays\":[5,7],\"times\":[\"09:00\"],\"until\":\"2026-11-29\"}", "2026-11-29T10:00", "none" },
};

static int64_t local_from_short(const char *s)
{
    int32_t day;
    char date[11];
    int h, m;
    if (strlen(s) != 16) return SR_NONE;
    memcpy(date, s, 10);
    date[10] = 0;
    if (!sched_parse_date(date, &day) || sscanf(s + 11, "%2d:%2d", &h, &m) != 2) return SR_NONE;
    return (int64_t)day * MIN_PER_DAY + h * 60 + m;
}

int sched_rule_selftest(void)
{
    int bad = 0;
    for (size_t i = 0; i < sizeof(CASES) / sizeof(CASES[0]); i++) {
        cJSON *j = cJSON_Parse(CASES[i].rule);
        if (j == NULL) { bad++; continue; }
        cJSON_AddStringToObject(j, "tz", "Asia/Ho_Chi_Minh");
        cJSON_AddNumberToObject(j, "utc_offset_min", 420);
        sched_rule_t r;
        const char *err = NULL;
        int64_t got = SR_NONE;
        const bool ok = sched_rule_parse(j, &r, &err);
        if (ok) {
            got = sched_rule_next(&r, local_from_short(CASES[i].after));
        }
        cJSON_Delete(j);
        const int64_t want = strcmp(CASES[i].expect, "none") == 0 ? SR_NONE
                                                                  : local_from_short(CASES[i].expect);
        if (!ok || got != want) {
            char g[40] = "none";
            if (got != SR_NONE) sched_format_local(got, 420, g, sizeof(g));
            ESP_LOGE(TAG, "SAI ca %u: %s sau %s -> %s (mong %s)%s", (unsigned)i, CASES[i].rule,
                     CASES[i].after, g, CASES[i].expect, ok ? "" : " [parse loi]");
            bad++;
        }
    }
    if (bad == 0) {
        ESP_LOGI(TAG, "Tu kiem tra luat lich: %u/%u ca DAT", (unsigned)(sizeof(CASES) / sizeof(CASES[0])),
                 (unsigned)(sizeof(CASES) / sizeof(CASES[0])));
    }
    return bad;
}
