/*
 * Lap lich - phia speaker, theo hop dong server "schedule-recurrence-1"
 * (document/Huong dan lap lich VIKA - ESP32.html).
 *
 * Luu ben trong phan vung NVS rieng "sched_nvs" (namespace "sched"):
 *   meta : state_id (danh tinh kho lich), mutation_seq, ACK cua mutation gan nhat
 *   jNN  : cau hinh lich NN dang JSON chuan tac (<= 1024 B) - chi khi active
 *   sNN  : ban ghi NN (rec_t: revision, tien do, marker inflight, record_state...)
 *   qNN  : bao cao schedule_fired chua gui duoc
 *
 * Ban ghi completed/deleted van chiem o (toi da 32) cho toi khi server gui
 * schedule_receipt.
 *
 * Moi ham chay trong control_task (mot luong) -> khong can mutex.
 */

#include "scheduler.h"
#include "sched_rule.h"
#include "sched_audio.h"
#include "sched_util.h"
#include "sched_canon.h"
#include "control_proto.h"
#include "control_channel.h"
#include "device_catalogue.h"
#include "vika_protocol.h"     /* vika_uuid4 */
#include "audio_output.h"
#include "voice_session.h"
#include "voice_backend.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "sched";

#define PROFILE         "schedule-recurrence-1"
#define MAX_SCHED       32
#define MAX_REPORTS     32
#define MAX_CONFIG      1024                   /* max_schedule_bytes (chuan tac) */
#define MAX_ACTIONS     4
#define SYNC_PAGE       6
#define DEFER_MAX_US    (60LL * 1000 * 1000)   /* audio nhuong thoai toi da 60 s */
#define ON_TIME_S       60                     /* tre <= min(60, grace) -> done */
#define DL_RETRY_US     (60LL * 1000 * 1000)
#define DL_MAX_TRIES    3
#define RESEND_US       (30LL * 1000 * 1000)

typedef enum { RS_ACTIVE = 0, RS_COMPLETED, RS_DELETED } rec_state_t;
typedef enum { AS_NONE = 0, AS_PENDING, AS_READY, AS_FAILED } asset_state_t;
typedef enum { K_NONE = 0, K_ACCEPTED, K_STORED, K_READY, K_DEGRADED, K_DELETED, K_FAILED } ack_t;
typedef enum { R_NONE = 0, R_DONE, R_LATE, R_MISSED, R_UNKNOWN, R_PARTIAL, R_INTERRUPTED } result_t;
typedef enum { A_PLAY = 0, A_DEVICE, A_CHIME } act_type_t;
typedef enum { S_PLAYED = 0, S_INTERRUPTED, S_ASSET_MISSING, S_SKIPPED, S_SUCCEEDED, S_FAILED,
               S_UNKNOWN } act_status_t;

/* --- luu ben (doi cau truc thi tang SCHEMA: kho cu bi xoa, state_id moi) --- */
#define SCHEMA 2

typedef struct {
    uint8_t  schema;
    uint8_t  last_ack;        /* ack_t cua mutation gan nhat */
    uint8_t  _pad[2];
    uint8_t  state_id[16];
    uint32_t mseq;            /* mutation_seq da xu ly (ben) */
    uint32_t last_req;        /* fnv1a request_id gan nhat */
    uint8_t  last_id[16];
    uint32_t last_rev;
    char     last_err[24];
} meta_t;

typedef struct {
    uint8_t  schema;
    uint8_t  rstate;          /* rec_state_t */
    uint8_t  enabled;
    uint8_t  asset_state;
    uint8_t  last_ack;        /* ack_t cua mutation gan nhat tren ban ghi nay */
    uint8_t  last_result;     /* result_t cua occurrence gan nhat */
    uint8_t  _pad[2];
    uint8_t  uuid[16];
    uint32_t revision;
    uint32_t mseq;            /* mutation_seq cua mutation gan nhat */
    uint32_t last_req;        /* fnv1a request_id gan nhat */
    uint32_t last_revision;   /* revision cua occurrence gan nhat, 0 = chua co */
    uint32_t processed;       /* processed_count tron doi */
    int64_t  last_planned;    /* cursor (phut dia phuong), SR_NONE */
    int64_t  inflight;        /* marker truoc effect, SR_NONE */
    int64_t  eff_from;        /* effective_from (phut dia phuong) */
    char     cfg_sha[65];
    char     req_id[37];      /* request_id gan nhat (cho ACK ready/degraded) */
    char     last_err[24];
} rec_t;

typedef struct {
    uint8_t  schema;
    uint8_t  result;
    uint8_t  n_act;
    uint8_t  finished;
    uint8_t  uuid[16];
    uint32_t revision;
    uint32_t seq;
    uint32_t processed;
    int64_t  planned;         /* phut dia phuong */
    int64_t  fired_ms;        /* epoch ms, -1 = khong co effect */
    int64_t  next;            /* phut dia phuong, SR_NONE */
    struct { uint8_t type, status; char err[22]; } act[MAX_ACTIONS];
} report_t;

/* --- RAM --- */
typedef struct {
    rec_t         st;
    sched_rule_t  rule;
    uint8_t       asset[16];       /* 0 neu khong co play_audio */
    bool          has_sound;
    uint32_t      grace_s;
    uint8_t       rep_times;
    uint16_t      rep_gap_s;
    int64_t       next;            /* lan den han ke (phut dia phuong), SR_NONE */
    int64_t       defer_until_us;
    int64_t       dl_next_us;
    uint8_t       dl_tries;
    uint8_t       rep_left;        /* repeat_audio con lai */
    int64_t       rep_at_us;
    int64_t       rep_deadline_ms; /* repeat khong keo dai qua grace/window */
    report_t     *held;            /* bao cao giu lai toi khi phat lai xong */
} entry_t;

static nvs_handle_t s_nvs;
static bool         s_ok;
static bool         s_active;           /* server da chon profile cua minh o hub_ready */
static meta_t       s_meta;
static char         s_state_id[37];
static entry_t     *s_e[MAX_SCHED];     /* cap phat khi co ban ghi - NULL = trong */
static uint8_t      s_rep_used[MAX_REPORTS];
static uint32_t     s_seq;
static int64_t      s_last_resend_us;

/* ============================================================ tien ich */

static uint32_t fnv1a(const char *s)
{
    uint32_t h = 2166136261u;
    for (; s && *s; s++) { h ^= (uint8_t)*s; h *= 16777619u; }
    return h;
}

static void key(char out[8], char p, int i) { snprintf(out, 8, "%c%02d", p, i); }

static int64_t now_local(void)
{
    const int64_t ms = ctl_time_now_ms();
    return ms < 0 ? SR_NONE : ms / 60000 + 420;   /* chi +07:00 */
}

static int64_t local_to_ms(int64_t local_min) { return (local_min - 420) * 60000; }

static bool voice_busy(void)
{
    return voice_session_is_streaming() || audio_output_is_active() || voice_backend_is_busy();
}

static void add_time(cJSON *o, const char *k, int64_t local_min)
{
    if (local_min == SR_NONE) {
        cJSON_AddNullToObject(o, k);
    } else {
        char b[32];
        sched_format_local(local_min, 420, b, sizeof(b));
        cJSON_AddStringToObject(o, k, b);
    }
}

/* epoch ms -> "YYYY-MM-DDTHH:MM:SS+07:00" */
static void add_time_ms(cJSON *o, const char *k, int64_t ms)
{
    if (ms < 0) {
        cJSON_AddNullToObject(o, k);
        return;
    }
    char b[32];
    sched_format_local(ms / 60000 + 420, 420, b, sizeof(b));
    const int sec = (int)((ms / 1000) % 60);
    b[17] = (char)('0' + sec / 10);
    b[18] = (char)('0' + sec % 10);
    cJSON_AddStringToObject(o, k, b);
}

static void add_uuid(cJSON *o, const char *k, const uint8_t u[16])
{
    char s[37];
    sched_uuid_format(u, s);
    cJSON_AddStringToObject(o, k, s);
}

static void add_opt_u32(cJSON *o, const char *k, uint32_t v)
{
    if (v) cJSON_AddNumberToObject(o, k, v);
    else   cJSON_AddNullToObject(o, k);
}

static const char *asset_str(uint8_t a)
{
    switch (a) {
    case AS_PENDING: return "pending";
    case AS_READY:   return "ready";
    case AS_FAILED:  return "failed";
    default:         return "none";
    }
}

static const char *rstate_str(uint8_t r)
{
    return r == RS_COMPLETED ? "completed" : r == RS_DELETED ? "deleted" : "active";
}

static const char *result_str(uint8_t r)
{
    static const char *const n[] = { NULL, "done", "late", "missed", "unknown", "partial", "interrupted" };
    return (r >= 1 && r <= 6) ? n[r] : NULL;
}

static const char *ack_str(uint8_t a)
{
    static const char *const n[] = { "", "accepted", "stored", "ready", "degraded", "deleted", "failed" };
    return a <= K_FAILED ? n[a] : "failed";
}

static int find_entry(const uint8_t u[16])
{
    for (int i = 0; i < MAX_SCHED; i++) {
        if (s_e[i] != NULL && memcmp(s_e[i]->st.uuid, u, 16) == 0) return i;
    }
    return -1;
}

static bool asset_referenced(const uint8_t asset[16])
{
    for (int i = 0; i < MAX_SCHED; i++) {
        if (s_e[i] != NULL && memcmp(s_e[i]->asset, asset, 16) == 0) return true;
    }
    return false;
}

static int64_t next_fire(const entry_t *e)
{
    return (e->st.rstate == RS_ACTIVE && e->st.enabled) ? e->next : SR_NONE;
}

/* ============================================================ NVS */

static bool save_meta(void)
{
    s_meta.schema = SCHEMA;
    return nvs_set_blob(s_nvs, "meta", &s_meta, sizeof(s_meta)) == ESP_OK &&
           nvs_commit(s_nvs) == ESP_OK;
}

static bool save_rec(int i)
{
    char k[8];
    key(k, 's', i);
    s_e[i]->st.schema = SCHEMA;
    return nvs_set_blob(s_nvs, k, &s_e[i]->st, sizeof(rec_t)) == ESP_OK &&
           nvs_commit(s_nvs) == ESP_OK;
}

static char *load_json(int i)
{
    char k[8];
    key(k, 'j', i);
    size_t len = 0;
    if (nvs_get_str(s_nvs, k, NULL, &len) != ESP_OK || len == 0 || len > MAX_CONFIG + 1) return NULL;
    char *buf = ctl_alloc(len);
    if (buf && nvs_get_str(s_nvs, k, buf, &len) != ESP_OK) {
        free(buf);
        buf = NULL;
    }
    return buf;
}

static void erase_key(char p, int i)
{
    char k[8];
    key(k, p, i);
    nvs_erase_key(s_nvs, k);
}

static void free_entry(int i)
{
    free(s_e[i]->held);
    free(s_e[i]);
    s_e[i] = NULL;
}

/* ============================================================ gui */

static int sched_send(cJSON *msg)
{
    cJSON_AddStringToObject(msg, "state_id", s_state_id);
    return control_channel_send(msg);   /* them connection_id/boot_id; -1 neu chua ket noi */
}

static void add_progress(cJSON *o, const entry_t *e)
{
    cJSON_AddNumberToObject(o, "processed_count", e->st.processed);
    add_time(o, "last_planned_at", e->st.last_planned);
    add_opt_u32(o, "last_revision", e->st.last_revision);
    add_time(o, "inflight_planned_at", e->st.inflight);
}

static void send_ack(const char *rid, uint32_t seq, const uint8_t id[16], uint32_t rev,
                     ack_t st, const char *error, int idx)
{
    cJSON *m = ctl_msg_new("schedule_ack");
    cJSON_AddStringToObject(m, "request_id", rid ? rid : "");
    if (id) add_uuid(m, "id", id);
    cJSON_AddNumberToObject(m, "revision", rev);
    cJSON_AddNumberToObject(m, "mutation_seq", seq);
    const entry_t *e = (idx >= 0) ? s_e[idx] : NULL;
    if (e && e->st.cfg_sha[0] && e->st.rstate == RS_ACTIVE) {
        cJSON_AddStringToObject(m, "config_sha256", e->st.cfg_sha);
    }
    cJSON_AddStringToObject(m, "status", ack_str(st));
    if (error && error[0]) cJSON_AddStringToObject(m, "error", error);
    if (e) {
        cJSON_AddStringToObject(m, "asset_status", asset_str(e->st.asset_state));
        add_time(m, "next_fire_at", next_fire(e));
    }
    add_time_ms(m, "evaluated_at", ctl_time_now_ms());
    if (e) {
        add_progress(m, e);
        cJSON_AddStringToObject(m, "record_state", rstate_str(e->st.rstate));
    }
    ESP_LOGI(TAG, "-> schedule_ack %s%s%s (seq %u)", ack_str(st), error ? " " : "", error ? error : "",
             (unsigned)seq);
    sched_send(m);
}

static const char *act_type_str(uint8_t t)
{
    return t == A_PLAY ? "play_audio" : t == A_DEVICE ? "device_command" : "chime";
}

static const char *act_status_str(uint8_t s)
{
    static const char *const n[] = { "played", "interrupted", "asset_missing", "skipped",
                                     "succeeded", "failed", "unknown" };
    return s < 7 ? n[s] : "unknown";
}

static int send_report(const report_t *r)
{
    cJSON *m = ctl_msg_new("schedule_fired");
    add_uuid(m, "id", r->uuid);
    cJSON_AddNumberToObject(m, "revision", r->revision);
    add_time(m, "planned_at", r->planned);
    add_time_ms(m, "fired_at", r->fired_ms);
    cJSON_AddStringToObject(m, "result", result_str(r->result) ? result_str(r->result) : "unknown");
    cJSON_AddBoolToObject(m, "finished", r->finished);
    cJSON_AddNumberToObject(m, "processed_count", r->processed);
    add_time(m, "next_fire_at", r->next);
    cJSON *a = cJSON_AddArrayToObject(m, "actions");
    for (int i = 0; i < r->n_act; i++) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddNumberToObject(o, "action_index", i);
        cJSON_AddStringToObject(o, "type", act_type_str(r->act[i].type));
        cJSON_AddStringToObject(o, "status", act_status_str(r->act[i].status));
        if (r->act[i].err[0]) cJSON_AddStringToObject(o, "error", r->act[i].err);
        cJSON_AddItemToArray(a, o);
    }
    ESP_LOGI(TAG, "-> schedule_fired %s (count %u%s)", result_str(r->result) ? result_str(r->result) : "?",
             (unsigned)r->processed, r->finished ? ", ket thuc" : "");
    return sched_send(m);
}

/* Gui ngay; chua gui duoc thi luu hang doi ben (bo ban cu nhat neu day - count/cursor
 * van dung vi nam trong ban ghi). */
static void queue_report(report_t *r)
{
    r->schema = SCHEMA;
    r->seq = ++s_seq;
    if (s_active && send_report(r) >= 0) return;

    int slot = -1;
    for (int i = 0; i < MAX_REPORTS && slot < 0; i++) if (!s_rep_used[i]) slot = i;
    char k[8];
    if (slot < 0) {
        uint32_t best = UINT32_MAX;
        for (int i = 0; i < MAX_REPORTS; i++) {
            report_t old;
            size_t len = sizeof(old);
            key(k, 'q', i);
            if (nvs_get_blob(s_nvs, k, &old, &len) == ESP_OK && old.seq < best) {
                best = old.seq;
                slot = i;
            }
        }
        if (slot < 0) slot = 0;
        ESP_LOGW(TAG, "Hang doi fired day - bo ban cu nhat (server se thay history_missing)");
    }
    key(k, 'q', slot);
    if (nvs_set_blob(s_nvs, k, r, sizeof(*r)) == ESP_OK && nvs_commit(s_nvs) == ESP_OK) {
        s_rep_used[slot] = 1;
    }
}

static void flush_reports(void)
{
    if (!s_active) return;
    bool erased = false;
    for (int i = 0; i < MAX_REPORTS; i++) {
        if (!s_rep_used[i]) continue;
        report_t r;
        size_t len = sizeof(r);
        char k[8];
        key(k, 'q', i);
        if (nvs_get_blob(s_nvs, k, &r, &len) != ESP_OK || len != sizeof(r)) {
            s_rep_used[i] = 0;
            continue;
        }
        if (send_report(&r) < 0) break;   /* mat ket noi - lan sau */
        nvs_erase_key(s_nvs, k);
        s_rep_used[i] = 0;
        erased = true;
    }
    if (erased) nvs_commit(s_nvs);
}

/* ============================================================ kiem tra cau hinh */

/* Phan tich "schedule" vao entry RAM. Khong dung NVS. */
static bool decode_schedule(const cJSON *s, entry_t *e, bool check_devices, const char **err)
{
    if (!sched_rule_parse(cJSON_GetObjectItemCaseSensitive(s, "rule"), &e->rule, err)) {
        return false;
    }
    *err = "invalid_schedule";
    const cJSON *acts = cJSON_GetObjectItemCaseSensitive(s, "actions");
    const int n = cJSON_IsArray(acts) ? cJSON_GetArraySize(acts) : 0;
    if (n < 1 || n > MAX_ACTIONS) return false;
    memset(e->asset, 0, 16);
    e->has_sound = false;
    int plays = 0;
    bool seen_sound = false;
    const cJSON *a;
    cJSON_ArrayForEach(a, acts) {
        const char *t = ctl_json_str(a, "type");
        if (strcmp(t, "play_audio") == 0) {
            const cJSON *as = cJSON_GetObjectItemCaseSensitive(a, "asset");
            uint8_t sha[32];
            const cJSON *bytes = cJSON_GetObjectItemCaseSensitive(as, "bytes");
            const char *fmt = ctl_json_str(as, "format");
            const size_t ulen = strlen(ctl_json_str(as, "url"));
            if (++plays > 1 || !sched_uuid_parse(ctl_json_str(as, "id"), e->asset) ||
                !sched_hex32_parse(ctl_json_str(as, "sha256"), sha) ||
                ulen == 0 || ulen > 192 || !cJSON_IsNumber(bytes)) {
                return false;
            }
            if (strcmp(fmt, "wav_ima_adpcm") != 0 && strcmp(fmt, "wav_pcm_s16le") != 0) {
                *err = "unsupported_format";
                return false;
            }
            if (bytes->valuedouble < 44 || bytes->valuedouble > SA_MAX_BYTES) {
                *err = "asset_too_large";
                return false;
            }
            seen_sound = true;
        } else if (strcmp(t, "chime") == 0) {
            seen_sound = true;
        } else if (strcmp(t, "device_command") == 0) {
            if (seen_sound) return false;   /* moi device_command dung truoc audio/chime */
            if (check_devices && catalogue_find(ctl_json_str(a, "device_id")) == NULL) {
                *err = "unknown_device";
                return false;
            }
            if (!cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(a, "dataMessage"))) return false;
        } else {
            return false;
        }
    }
    e->has_sound = seen_sound;

    const cJSON *rep = cJSON_GetObjectItemCaseSensitive(s, "repeat_audio");
    e->rep_times = 0;
    e->rep_gap_s = 60;
    if (rep && !cJSON_IsNull(rep)) {
        const cJSON *t = cJSON_GetObjectItemCaseSensitive(rep, "times");
        const cJSON *g = cJSON_GetObjectItemCaseSensitive(rep, "gap_s");
        if (!cJSON_IsObject(rep) || !cJSON_IsNumber(t) || !cJSON_IsNumber(g) ||
            t->valuedouble < 0 || t->valuedouble > 3 || g->valuedouble < 1 || g->valuedouble > 3600) {
            return false;
        }
        if (t->valuedouble > 0 && plays == 0) return false;   /* chi dung khi co play_audio */
        e->rep_times = (uint8_t)t->valuedouble;
        e->rep_gap_s = (uint16_t)g->valuedouble;
    }
    const cJSON *gr = cJSON_GetObjectItemCaseSensitive(s, "missed_grace_s");
    int grace = 600;
    if (gr && !cJSON_IsNull(gr)) {
        if (!cJSON_IsNumber(gr) || gr->valuedouble < 0 || gr->valuedouble > 86400) return false;
        grace = (int)gr->valuedouble;
    }
    e->grace_s = (uint32_t)grace;
    const cJSON *lb = cJSON_GetObjectItemCaseSensitive(s, "label");
    if (lb && !cJSON_IsNull(lb) && (!cJSON_IsString(lb) || strlen(lb->valuestring) > 48)) return false;
    *err = NULL;
    return true;
}

static void recompute_next(entry_t *e)
{
    e->next = SR_NONE;
    if (e->st.rstate != RS_ACTIVE) return;
    if (e->rule.count && e->st.processed >= e->rule.count) return;
    int64_t after = e->st.eff_from - 1;
    if (e->st.last_planned != SR_NONE && e->st.last_planned > after) after = e->st.last_planned;
    if (e->st.inflight != SR_NONE && e->st.inflight > after) after = e->st.inflight;
    e->next = sched_rule_next(&e->rule, after);
}

/* expected_progress (neu co) phai khop ban da doi soat. */
static bool progress_matches(const cJSON *msg, const entry_t *e)
{
    const cJSON *p = cJSON_GetObjectItemCaseSensitive(msg, "expected_progress");
    if (p == NULL || cJSON_IsNull(p)) return true;
    if (!cJSON_IsObject(p)) return false;
    const cJSON *rv = cJSON_GetObjectItemCaseSensitive(p, "revision");
    const cJSON *pc = cJSON_GetObjectItemCaseSensitive(p, "processed_count");
    const cJSON *lr = cJSON_GetObjectItemCaseSensitive(p, "last_revision");
    if (!cJSON_IsNumber(rv) || (uint32_t)rv->valuedouble != e->st.revision) return false;
    if (!cJSON_IsNumber(pc) || (uint32_t)pc->valuedouble != e->st.processed) return false;
    const uint32_t lrv = cJSON_IsNumber(lr) ? (uint32_t)lr->valuedouble : 0;
    if (lrv != e->st.last_revision) return false;
    const cJSON *lp = cJSON_GetObjectItemCaseSensitive(p, "last_planned_at");
    const int64_t lpv = cJSON_IsString(lp) ? sched_parse_iso_local(lp->valuestring, 420) : SR_NONE;
    if (lpv != e->st.last_planned) return false;
    const cJSON *ip = cJSON_GetObjectItemCaseSensitive(p, "inflight_planned_at");
    const int64_t ipv = cJSON_IsString(ip) ? sched_parse_iso_local(ip->valuestring, 420) : SR_NONE;
    return ipv == e->st.inflight;
}

/* ============================================================ mutation chung */

typedef struct {
    const char *rid;
    uint32_t    seq;
    uint32_t    rhash;
    uint8_t     id[16];
    uint32_t    rev;
} mut_t;

/* Ket qua tu choi ben: tieu thu mutation_seq, giu cau hinh truoc. */
static void fail_durable(const mut_t *m, const char *err, int idx)
{
    s_meta.mseq = m->seq;
    s_meta.last_req = m->rhash;
    s_meta.last_ack = K_FAILED;
    memcpy(s_meta.last_id, m->id, 16);
    s_meta.last_rev = m->rev;
    strlcpy(s_meta.last_err, err, sizeof(s_meta.last_err));
    save_meta();
    send_ack(m->rid, m->seq, m->id, m->rev, K_FAILED, err, idx);
}

/* Ghi nhan mutation thanh cong tren ban ghi idx (ban ghi da duoc luu truoc). */
static void commit_meta(const mut_t *m, ack_t st)
{
    s_meta.mseq = m->seq;
    s_meta.last_req = m->rhash;
    s_meta.last_ack = (uint8_t)st;
    memcpy(s_meta.last_id, m->id, 16);
    s_meta.last_rev = m->rev;
    s_meta.last_err[0] = 0;
    save_meta();
}

static void mark_rec_mutation(entry_t *e, const mut_t *m, ack_t st)
{
    e->st.mseq = m->seq;
    e->st.last_req = m->rhash;
    e->st.last_ack = (uint8_t)st;
    strlcpy(e->st.req_id, m->rid, sizeof(e->st.req_id));
}

/* Doc phan chung; tra false neu da tra loi xong (replay / tu choi). */
static bool mut_begin(const cJSON *msg, mut_t *m, const char *id_str, const cJSON *revj)
{
    memset(m, 0, sizeof(*m));
    m->rid = ctl_json_str(msg, "request_id");
    m->rhash = fnv1a(m->rid);
    const cJSON *sq = cJSON_GetObjectItemCaseSensitive(msg, "mutation_seq");
    m->seq = cJSON_IsNumber(sq) && sq->valuedouble >= 1 ? (uint32_t)sq->valuedouble : 0;
    const bool id_ok = sched_uuid_parse(id_str, m->id);
    m->rev = cJSON_IsNumber(revj) && revj->valuedouble >= 1 ? (uint32_t)revj->valuedouble : 0;

    /* 1. Thu lai cung request_id: tra lai ACK cu, KHONG ap dung lan hai */
    if (m->rid[0]) {
        const int idx = id_ok ? find_entry(m->id) : -1;
        if (idx >= 0 && s_e[idx]->st.last_req == m->rhash) {
            ESP_LOGW(TAG, "request_id lap lai - gui lai ACK cu");
            send_ack(m->rid, s_e[idx]->st.mseq, m->id, s_e[idx]->st.revision,
                     (ack_t)s_e[idx]->st.last_ack, NULL, idx);
            return false;
        }
        if (s_meta.last_req == m->rhash && s_meta.last_ack != K_NONE) {
            ESP_LOGW(TAG, "request_id lap lai - gui lai ACK cu");
            send_ack(m->rid, s_meta.mseq, s_meta.last_id, s_meta.last_rev, (ack_t)s_meta.last_ack,
                     s_meta.last_err, find_entry(s_meta.last_id));
            return false;
        }
    }
    /* 2. Dung kho lich */
    const char *sid = ctl_json_str(msg, "state_id");
    if (sid[0] && strcasecmp(sid, s_state_id) != 0) {
        ESP_LOGW(TAG, "state_id khac kho hien tai (%s) - tu choi", sid);
        send_ack(m->rid, m->seq, id_ok ? m->id : NULL, m->rev, K_FAILED, "state_mismatch", -1);
        return false;
    }
    /* 3. Thu tu mutation */
    if (m->seq == 0 || m->seq <= s_meta.mseq) {
        ESP_LOGW(TAG, "mutation_seq %u <= %u da xu ly - tu choi", (unsigned)m->seq, (unsigned)s_meta.mseq);
        send_ack(m->rid, m->seq, id_ok ? m->id : NULL, m->rev, K_FAILED, "stale_mutation_seq", -1);
        return false;
    }
    if (m->seq != s_meta.mseq + 1) {
        ESP_LOGW(TAG, "mutation_seq nhay %u -> %u", (unsigned)s_meta.mseq, (unsigned)m->seq);
    }
    if (!id_ok || m->rev == 0) {
        fail_durable(m, "invalid_schedule", -1);
        return false;
    }
    return true;
}

/* ============================================================ upsert / delete */

static int free_slot(void)
{
    for (int i = 0; i < MAX_SCHED; i++) if (s_e[i] == NULL) return i;
    return -1;
}

static void handle_upsert(const cJSON *msg)
{
    const cJSON *s = cJSON_GetObjectItemCaseSensitive(msg, "schedule");
    mut_t m;
    if (!mut_begin(msg, &m, ctl_json_str(s, "id"), cJSON_GetObjectItemCaseSensitive(s, "revision"))) {
        return;
    }
    const int64_t now = now_local();
    int idx = find_entry(m.id);
    entry_t *old = idx >= 0 ? s_e[idx] : NULL;

    /* Cau hinh chuan tac + hash */
    size_t clen = 0;
    char *canon = cJSON_IsObject(s) ? sched_canon_alloc(s, &clen) : NULL;
    if (canon == NULL) { fail_durable(&m, "invalid_schedule", idx); return; }
    if (clen > MAX_CONFIG) { free(canon); fail_durable(&m, "schedule_too_large", idx); return; }
    char sha[65];
    sched_sha256_hex(canon, clen, sha);
    const char *given = ctl_json_str(msg, "config_sha256");
    if (given[0] && strcasecmp(given, sha) != 0) {
        ESP_LOGW(TAG, "config_sha256 server %.12s.. != tinh %.12s.. (van nhan, dung gia tri server)", given, sha);
    }
    const char *cfg = given[0] ? given : sha;

    if (old) {
        if (old->st.rstate != RS_ACTIVE) { free(canon); fail_durable(&m, "record_terminal", idx); return; }
        if (m.rev < old->st.revision)    { free(canon); fail_durable(&m, "stale_revision", idx); return; }
        if (m.rev == old->st.revision) {
            free(canon);
            if (strcasecmp(cfg, old->st.cfg_sha) != 0) { fail_durable(&m, "revision_conflict", idx); return; }
            const ack_t st = old->st.asset_state == AS_PENDING ? K_ACCEPTED : K_STORED;
            mark_rec_mutation(old, &m, st);
            save_rec(idx);
            commit_meta(&m, st);
            send_ack(m.rid, m.seq, m.id, m.rev, st, NULL, idx);
            return;
        }
        if (!progress_matches(msg, old)) {
            free(canon);
            ESP_LOGW(TAG, "expected_progress khong khop - giu ban cu");
            fail_durable(&m, "progress_conflict", idx);
            return;
        }
    }

    entry_t *ne = calloc(1, sizeof(entry_t));
    if (ne == NULL) { free(canon); fail_durable(&m, "storage_full", idx); return; }
    const char *err = NULL;
    if (!decode_schedule(s, ne, true, &err)) {
        free(ne);
        free(canon);
        fail_durable(&m, err ? err : "invalid_schedule", idx);
        return;
    }
    if (now == SR_NONE) { free(ne); free(canon); fail_durable(&m, "clock_not_synced", idx); return; }
    int64_t eff = sched_parse_iso_local(ctl_json_str(s, "effective_from"), 420);
    if (eff == SR_NONE) {
        ESP_LOGW(TAG, "Thieu effective_from - dung gio hien tai");
        eff = now;
    }
    if (old && ne->rule.count && ne->rule.count <= old->st.processed) {
        free(ne);
        free(canon);
        fail_durable(&m, "count_not_above_processed", idx);
        return;
    }
    if (idx < 0 && (idx = free_slot()) < 0) {
        free(ne);
        free(canon);
        fail_durable(&m, "storage_full", -1);
        return;
    }

    rec_t *st = &ne->st;
    memcpy(st->uuid, m.id, 16);
    st->rstate = RS_ACTIVE;
    st->revision = m.rev;
    st->enabled = !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(s, "enabled"));
    st->eff_from = eff;
    strlcpy(st->cfg_sha, cfg, sizeof(st->cfg_sha));
    /* Doi rule van giu lifetime count / cursor / evidence cu */
    st->processed     = old ? old->st.processed : 0;
    st->last_planned  = old ? old->st.last_planned : SR_NONE;
    st->last_revision = old ? old->st.last_revision : 0;
    st->last_result   = old ? old->st.last_result : R_NONE;
    st->inflight      = SR_NONE;
    recompute_next(ne);
    if (old == NULL && ne->next == SR_NONE) {
        free(ne);
        free(canon);
        fail_durable(&m, "no_future_occurrence", -1);
        return;
    }
    const bool has_asset = !sched_uuid_is_zero(ne->asset);
    st->asset_state = !has_asset ? AS_NONE : sched_audio_has(ne->asset) ? AS_READY : AS_PENDING;
    const ack_t ack = st->asset_state == AS_PENDING ? K_ACCEPTED : K_STORED;
    mark_rec_mutation(ne, &m, ack);

    /* Ghi ben: cau hinh roi ban ghi. Mat dien giua chung -> luc nap rev/sha khong khop -> ban cu. */
    char k[8];
    key(k, 'j', idx);
    entry_t *prev = s_e[idx];
    s_e[idx] = ne;
    const bool ok = nvs_set_str(s_nvs, k, canon) == ESP_OK && save_rec(idx);
    free(canon);
    if (!ok) {
        ESP_LOGE(TAG, "Ghi NVS that bai");
        s_e[idx] = prev;
        free(ne);
        if (prev) {
            /* khoi phuc cau hinh cu tren flash khong lam duoc o day - ban ghi van dung trong RAM */
            save_rec(idx);
        } else {
            erase_key('j', idx);
            erase_key('s', idx);
            nvs_commit(s_nvs);
        }
        fail_durable(&m, "storage_full", prev ? idx : -1);
        return;
    }
    if (prev) {
        if (memcmp(prev->asset, ne->asset, 16) != 0) sched_audio_cancel_download(prev->asset);
        free(prev->held);
        free(prev);
    }
    commit_meta(&m, ack);

    char nf[32] = "khong co";
    if (next_fire(ne) != SR_NONE) sched_format_local(ne->next, 420, nf, sizeof(nf));
    ESP_LOGI(TAG, "Luu lich rev %u (%s)%s, lan ke: %s", (unsigned)m.rev, ctl_json_str(s, "label"),
             st->enabled ? "" : " [tam dung]", nf);
    send_ack(m.rid, m.seq, m.id, m.rev, ack, NULL, idx);
}

static void handle_delete(const cJSON *msg)
{
    mut_t m;
    if (!mut_begin(msg, &m, ctl_json_str(msg, "id"), cJSON_GetObjectItemCaseSensitive(msg, "revision"))) {
        return;
    }
    int idx = find_entry(m.id);
    if (idx >= 0) {
        entry_t *e = s_e[idx];
        if (e->st.rstate == RS_DELETED) { fail_durable(&m, "record_terminal", idx); return; }
        if (m.rev <= e->st.revision)    { fail_durable(&m, "stale_revision", idx); return; }
        if (!progress_matches(msg, e))  { fail_durable(&m, "progress_conflict", idx); return; }
        e->st.rstate = RS_DELETED;
    } else {
        /* Chua tung co (hoac da receipt): ghi ban ghi deleted de chan upsert cu den muon */
        if ((idx = free_slot()) < 0) { fail_durable(&m, "storage_full", -1); return; }
        s_e[idx] = calloc(1, sizeof(entry_t));
        if (s_e[idx] == NULL) { fail_durable(&m, "storage_full", -1); return; }
        memcpy(s_e[idx]->st.uuid, m.id, 16);
        s_e[idx]->st.rstate = RS_DELETED;
        s_e[idx]->st.last_planned = SR_NONE;
        s_e[idx]->st.inflight = SR_NONE;
    }
    entry_t *e = s_e[idx];
    e->st.revision = m.rev;
    e->st.cfg_sha[0] = 0;
    e->next = SR_NONE;
    e->rep_left = 0;
    if (e->held) { queue_report(e->held); free(e->held); e->held = NULL; }
    mark_rec_mutation(e, &m, K_DELETED);
    erase_key('j', idx);
    if (!save_rec(idx)) {
        fail_durable(&m, "storage_full", idx);
        return;
    }
    commit_meta(&m, K_DELETED);
    ESP_LOGI(TAG, "Xoa lich rev %u (giu ban ghi toi khi co receipt)", (unsigned)m.rev);
    send_ack(m.rid, m.seq, m.id, m.rev, K_DELETED, NULL, idx);
}

/* ============================================================ sync / receipt */

/* Mot muc cua snapshot; record_sha256 = SHA-256 JSON chuan tac cua chinh muc (khong gom
 * truong record_sha256). out_sha (tuy chon) nhan gia tri do. */
static cJSON *sync_item(const entry_t *e, char out_sha[65])
{
    cJSON *o = cJSON_CreateObject();
    add_uuid(o, "id", e->st.uuid);
    cJSON_AddNumberToObject(o, "revision", e->st.revision);
    if (e->st.cfg_sha[0]) cJSON_AddStringToObject(o, "config_sha256", e->st.cfg_sha);
    else                  cJSON_AddNullToObject(o, "config_sha256");
    cJSON_AddStringToObject(o, "record_state", rstate_str(e->st.rstate));
    add_progress(o, e);
    const char *lr = result_str(e->st.last_result);
    if (lr) cJSON_AddStringToObject(o, "last_result", lr);
    else    cJSON_AddNullToObject(o, "last_result");
    add_time(o, "next_fire_at", next_fire(e));
    /* Luon la chuoi (none/pending/ready/failed), ke ca ban ghi completed/deleted */
    cJSON_AddStringToObject(o, "asset_status", asset_str(e->st.asset_state));
    /* Dung bo truong cua mau wire.sync_carried_progress - them truong la lam lech record_sha256 */
    char sha[65] = "";
    char *c = sched_canon_alloc(o, NULL);
    if (c) {
        sched_sha256_hex(c, strlen(c), sha);
        free(c);
    }
    cJSON_AddStringToObject(o, "record_sha256", sha);
    if (out_sha) strlcpy(out_sha, sha, 65);
    return o;
}

static void handle_sync_request(const cJSON *msg)
{
    const char *rid = ctl_json_str(msg, "request_id");
    int total = 0;
    for (int i = 0; i < MAX_SCHED; i++) if (s_e[i]) total++;
    const int pages = total == 0 ? 1 : (total + SYNC_PAGE - 1) / SYNC_PAGE;
    char snap[CTL_UUID_LEN];
    vika_uuid4(snap);
    const int64_t at = ctl_time_now_ms();

    int i = 0;
    for (int page = 0; page < pages; page++) {
        cJSON *m = ctl_msg_new("schedule_sync");
        cJSON_AddStringToObject(m, "request_id", rid);
        cJSON_AddStringToObject(m, "snapshot_id", snap);
        add_time_ms(m, "snapshot_at", at);
        cJSON_AddNumberToObject(m, "mutation_seq", s_meta.mseq);
        cJSON_AddNumberToObject(m, "page", page);
        cJSON_AddNumberToObject(m, "pages", pages);
        cJSON_AddBoolToObject(m, "complete", true);
        cJSON *items = cJSON_AddArrayToObject(m, "items");
        int added = 0;
        for (; i < MAX_SCHED && added < SYNC_PAGE; i++) {
            if (s_e[i] == NULL) continue;
            cJSON_AddItemToArray(items, sync_item(s_e[i], NULL));
            added++;
        }
        ESP_LOGI(TAG, "-> schedule_sync trang %d/%d (%d muc, seq %u)", page + 1, pages, added,
                 (unsigned)s_meta.mseq);
        if (sched_send(m) < 0) return;
    }
}

static void handle_receipt(const cJSON *msg)
{
    const cJSON *items = cJSON_GetObjectItemCaseSensitive(msg, "items");
    const cJSON *it;
    bool any = false;
    cJSON_ArrayForEach(it, items) {
        uint8_t u[16];
        if (!sched_uuid_parse(ctl_json_str(it, "id"), u)) continue;
        const int idx = find_entry(u);
        const cJSON *rv = cJSON_GetObjectItemCaseSensitive(it, "revision");
        if (idx < 0 || !cJSON_IsNumber(rv)) continue;
        entry_t *e = s_e[idx];
        if (e->st.rstate == RS_ACTIVE || e->st.inflight != SR_NONE ||
            (uint32_t)rv->valuedouble != e->st.revision) {
            ESP_LOGW(TAG, "receipt khong ap dung (ban ghi active / khac revision)");
            continue;
        }
        char sha[65];
        cJSON_Delete(sync_item(e, sha));
        if (strcasecmp(sha, ctl_json_str(it, "record_sha256")) != 0) {
            ESP_LOGW(TAG, "receipt record_sha256 khac ban tinh %.12s.. - van thu hoi ban ghi terminal", sha);
        }
        erase_key('j', idx);
        erase_key('s', idx);
        free_entry(idx);   /* asset khong con ai dung -> o audio duoc tai su dung */
        any = true;
    }
    if (any) {
        nvs_commit(s_nvs);
        ESP_LOGI(TAG, "Thu hoi ban ghi theo schedule_receipt");
    }
}

/* ============================================================ thuc thi */

static uint8_t run_play(entry_t *e)
{
    if (e->st.asset_state != AS_READY || !sched_audio_has(e->asset)) {
        audio_output_play_chime();   /* chuong trung tinh, khong dung audio cu */
        return S_ASSET_MISSING;
    }
    switch (sched_audio_play(e->asset)) {
    case SA_PLAY_OK:          return S_PLAYED;
    case SA_PLAY_INTERRUPTED: return S_INTERRUPTED;
    case SA_PLAY_BUSY:        return S_INTERRUPTED;
    default:
        audio_output_play_chime();
        return S_ASSET_MISSING;
    }
}

/* Chay cac action cua occurrence `planned`. skip_audio: thoai van ban sau khi cho. */
static void execute(int idx, int64_t planned, bool skip_audio, report_t *r)
{
    entry_t *e = s_e[idx];
    const int64_t now_ms = ctl_time_now_ms();
    const int64_t delay_s = (now_ms - local_to_ms(planned)) / 1000;
    const int64_t on_time = e->grace_s < ON_TIME_S ? e->grace_s : ON_TIME_S;
    r->fired_ms = now_ms;
    const uint8_t base = delay_s <= on_time ? R_DONE : R_LATE;

    /* Marker ben TRUOC effect: mat dien giua chung -> luc boot resolve unknown mot lan */
    e->st.inflight = planned;
    save_rec(idx);

    char *js = load_json(idx);
    cJSON *s = js ? cJSON_Parse(js) : NULL;
    free(js);
    const cJSON *acts = cJSON_GetObjectItemCaseSensitive(s, "actions");
    bool stop = false, effect = false, partial = false, unknown = false, interrupted = false;
    bool played = false;
    const cJSON *a;
    cJSON_ArrayForEach(a, acts) {
        if (r->n_act >= MAX_ACTIONS) break;
        const char *t = ctl_json_str(a, "type");
        const uint8_t type = strcmp(t, "play_audio") == 0 ? A_PLAY : strcmp(t, "chime") == 0 ? A_CHIME : A_DEVICE;
        uint8_t st;
        char err[22] = "";
        if (stop) {
            st = S_SKIPPED;
            strlcpy(err, "prior_action_failed", sizeof(err));
        } else if (type != A_DEVICE && skip_audio) {
            st = S_SKIPPED;
            strlcpy(err, "voice_busy", sizeof(err));
            if (!effect) interrupted = true;
        } else if (type == A_PLAY) {
            st = run_play(e);
            played = (st == S_PLAYED);
            if (st == S_ASSET_MISSING) partial = true;
            effect = true;
        } else if (type == A_CHIME) {
            st = (audio_output_play_chime() == ESP_OK) ? S_PLAYED : S_INTERRUPTED;
            effect = true;
        } else {
            char derr[48] = "";
            const char *res = control_exec_scheduled_command(a, derr, sizeof(derr));
            strlcpy(err, derr, sizeof(err));
            if (strcmp(res, "succeeded") == 0) {
                st = S_SUCCEEDED;
                effect = true;
            } else if (strcmp(res, "unknown") == 0) {
                st = S_UNKNOWN;
                if (effect) partial = true; else unknown = true;
                stop = true;
            } else {
                st = S_FAILED;
                partial = true;
                stop = true;
            }
        }
        r->act[r->n_act].type = type;
        r->act[r->n_act].status = st;
        strlcpy(r->act[r->n_act].err, err, sizeof(r->act[0].err));
        r->n_act++;
    }
    cJSON_Delete(s);
    r->result = unknown ? R_UNKNOWN : partial ? R_PARTIAL : interrupted ? R_INTERRUPTED : base;

    /* repeat_audio: chi khi da phat tron ven; khong keo dai qua grace / window */
    e->rep_left = played ? e->rep_times : 0;
    e->rep_at_us = esp_timer_get_time() + (int64_t)e->rep_gap_s * 1000000;
    e->rep_deadline_ms = local_to_ms(planned) + (int64_t)e->grace_s * 1000;
    if (e->rule.repeat == SR_INTERVAL) {
        const int64_t wend = local_to_ms((planned / 1440) * 1440 + e->rule.win_end);
        if (wend < e->rep_deadline_ms) e->rep_deadline_ms = wend;
    }
}

/* Ghi tien do sau mot occurrence (da chay hoac bi lo). persist=false: chi RAM
 * (lo hang loat - ghi mot lan o cuoi). */
static void finish_occurrence(int idx, int64_t planned, report_t *r, bool persist)
{
    entry_t *e = s_e[idx];
    e->st.processed++;
    e->st.last_planned = planned;
    e->st.last_revision = e->st.revision;
    e->st.last_result = r->result;
    e->st.inflight = SR_NONE;
    recompute_next(e);
    const bool done = e->next == SR_NONE;
    memcpy(r->uuid, e->st.uuid, 16);
    r->revision = e->st.revision;
    r->planned = planned;
    r->processed = e->st.processed;
    r->finished = done;
    r->next = done ? SR_NONE : e->next;
    if (done) {
        ESP_LOGI(TAG, "Lich hoan tat sau %u lan (giu ban ghi toi khi co receipt)", (unsigned)e->st.processed);
        e->st.rstate = RS_COMPLETED;
        erase_key('j', idx);
        persist = true;
    }
    if (persist) save_rec(idx);
}

/* Occurrence co con trong grace (va trong window cua interval) khong. */
static bool within_grace(const entry_t *e, int64_t occ, int64_t now_ms)
{
    const int64_t t0 = local_to_ms(occ);
    if (now_ms - t0 > (int64_t)e->grace_s * 1000 + 59999) return false;   /* do phan giai phut */
    if (e->rule.repeat == SR_INTERVAL &&
        now_ms >= local_to_ms((occ / 1440) * 1440 + e->rule.win_end)) {
        return false;
    }
    return true;
}

static void flush_held(entry_t *e)
{
    e->rep_left = 0;
    if (e->held) {
        queue_report(e->held);
        free(e->held);
        e->held = NULL;
    }
}

static void process_due(int idx, int64_t now)
{
    entry_t *e = s_e[idx];
    int miss_reports = 0;
    bool dirty = false;
    int guard = 0;
    const int64_t now_ms = ctl_time_now_ms();

    /* Luu y: finish_occurrence() co the chuyen lich sang completed -> kiem rstate moi vong. */
    while (e->st.rstate == RS_ACTIVE && e->next != SR_NONE && e->next <= now && guard++ < 5000) {
        const int64_t occ = e->next;
        const int64_t after = sched_rule_next(&e->rule, occ);
        /* Cat theo count con lai truoc, roi chi moc gan nhat trong tap do duoc chay */
        const bool last_by_count = e->rule.count && e->st.processed + 1 >= e->rule.count;
        const bool latest = last_by_count || after == SR_NONE || after > now;
        report_t r;
        memset(&r, 0, sizeof(r));
        r.fired_ms = -1;

        if (latest && within_grace(e, occ, now_ms)) {
            bool skip_audio = false;
            if (e->has_sound && voice_busy()) {
                const int64_t t = esp_timer_get_time();
                if (e->defer_until_us == 0) {
                    e->defer_until_us = t + DEFER_MAX_US;
                    ESP_LOGI(TAG, "Den han nhung dang co luot thoai - nhuong toi da 60 s");
                }
                if (t < e->defer_until_us && within_grace(e, occ, ctl_time_now_ms())) return;
                skip_audio = true;
            }
            e->defer_until_us = 0;
            flush_held(e);   /* occurrence moi huy repeat cu con cho */
            ESP_LOGI(TAG, "Chay lich rev %u", (unsigned)e->st.revision);
            execute(idx, occ, skip_audio, &r);
        } else {
            r.result = R_MISSED;
        }
        const bool held = (r.result != R_MISSED && e->rep_left > 0);
        const bool bulk_miss = (r.result == R_MISSED && !latest);
        finish_occurrence(idx, occ, &r, !bulk_miss);
        dirty = dirty || bulk_miss;
        if (held) {
            e->held = ctl_alloc(sizeof(report_t));
            if (e->held) { *e->held = r; continue; }
            e->rep_left = 0;
        }
        /* Lo nhieu lan: chi bao chi tiet 3 lan, cac lan khac chi tinh vao count/cursor */
        if (bulk_miss && ++miss_reports > 3) continue;
        queue_report(&r);
    }
    if (dirty && e->st.rstate == RS_ACTIVE) save_rec(idx);
}

static void process_repeats(entry_t *e)
{
    if (e->rep_left == 0 && e->held == NULL) return;
    if (e->rep_left > 0 && ctl_time_now_ms() > e->rep_deadline_ms) {
        flush_held(e);
        return;
    }
    if (e->rep_left == 0 || esp_timer_get_time() < e->rep_at_us || voice_busy()) {
        if (e->rep_left == 0) flush_held(e);
        return;
    }
    const sa_play_result_t pr = sched_audio_play(e->asset);
    e->rep_left = (pr == SA_PLAY_OK) ? e->rep_left - 1 : 0;   /* wake ngat phan con lai */
    e->rep_at_us = esp_timer_get_time() + (int64_t)e->rep_gap_s * 1000000;
    if (e->rep_left == 0) flush_held(e);
}

/* ============================================================ tai audio */

static bool dl_should_pause(void)
{
    return voice_busy();
}

static void process_download(void)
{
    if (voice_busy()) return;
    const int64_t t = esp_timer_get_time();
    for (int i = 0; i < MAX_SCHED; i++) {
        entry_t *e = s_e[i];
        if (e == NULL || e->st.rstate != RS_ACTIVE || e->st.asset_state != AS_PENDING ||
            t < e->dl_next_us) {
            continue;
        }
        char *js = load_json(i);
        cJSON *s = js ? cJSON_Parse(js) : NULL;
        free(js);
        const cJSON *as = NULL, *a;
        cJSON_ArrayForEach(a, cJSON_GetObjectItemCaseSensitive(s, "actions")) {
            if (strcmp(ctl_json_str(a, "type"), "play_audio") == 0) {
                as = cJSON_GetObjectItemCaseSensitive(a, "asset");
            }
        }
        uint8_t sha[32];
        const cJSON *bytes = cJSON_GetObjectItemCaseSensitive(as, "bytes");
        const char *err = "download_failed";
        sa_dl_result_t res = SA_DL_FAILED;
        if (as && cJSON_IsNumber(bytes) && sched_hex32_parse(ctl_json_str(as, "sha256"), sha)) {
            ESP_LOGI(TAG, "Tai cau nhac %s", ctl_json_str(as, "url"));
            res = sched_audio_download(e->asset, ctl_json_str(as, "url"), (uint32_t)bytes->valuedouble,
                                       sha, dl_should_pause, asset_referenced, &err);
        }
        cJSON_Delete(s);

        if (res == SA_DL_DONE) {
            /* cac lich khac dung chung asset nay cung san sang */
            for (int j = 0; j < MAX_SCHED; j++) {
                entry_t *x = s_e[j];
                if (x && x->st.rstate == RS_ACTIVE && x->st.asset_state == AS_PENDING &&
                    memcmp(x->asset, e->asset, 16) == 0) {
                    x->st.asset_state = AS_READY;
                    save_rec(j);
                    send_ack(x->st.req_id, x->st.mseq, x->st.uuid, x->st.revision, K_READY, NULL, j);
                }
            }
        } else if (res == SA_DL_PAUSED) {
            e->dl_next_us = t + 5LL * 1000 * 1000;
        } else {
            const bool permanent = err && (strcmp(err, "http_401") == 0 || strcmp(err, "http_404") == 0 ||
                                           strcmp(err, "bad_wav") == 0 || strcmp(err, "asset_too_large") == 0 ||
                                           strcmp(err, "hash_mismatch") == 0);
            if (permanent || ++e->dl_tries >= DL_MAX_TRIES) {
                e->st.asset_state = AS_FAILED;
                strlcpy(e->st.last_err, err ? err : "download_failed", sizeof(e->st.last_err));
                save_rec(i);
                ESP_LOGE(TAG, "Khong tai duoc cau nhac: %s - lich se dung chuong", err);
                send_ack(e->st.req_id, e->st.mseq, e->st.uuid, e->st.revision, K_DEGRADED, err, i);
            } else {
                e->dl_next_us = t + DL_RETRY_US;
            }
        }
        return;   /* moi vong lap toi da mot file */
    }
}

/* ============================================================ API */

bool scheduler_owns(const char *type)
{
    return s_ok && strncmp(type, "schedule_", 9) == 0;
}

void scheduler_handle_message(const cJSON *msg, const char *type)
{
    if (!s_active) {
        ESP_LOGW(TAG, "%s nhung hub_ready khong chon profile %s - bo qua", type, PROFILE);
        return;
    }
    if (strcmp(type, "schedule_upsert") == 0)            handle_upsert(msg);
    else if (strcmp(type, "schedule_delete") == 0)       handle_delete(msg);
    else if (strcmp(type, "schedule_sync_request") == 0) handle_sync_request(msg);
    else if (strcmp(type, "schedule_receipt") == 0)      handle_receipt(msg);
    else ESP_LOGW(TAG, "Ban tin lich chua ho tro: %s", type);
}

void scheduler_write_hello(jw_t *w)
{
    if (!s_ok) return;
    jw_key(w, "scheduling");
    jw_raw(w, "{\"protocol\":1,");
    jw_kv_str(w, "profile", PROFILE, true);
    jw_kv_str(w, "state_id", s_state_id, true);
    jw_kv_int(w, "mutation_seq", (long)s_meta.mseq, true);
    jw_kv_int(w, "max_records", MAX_SCHED, true);
    jw_kv_int(w, "max_schedule_bytes", MAX_CONFIG, false);
    jw_raw(w, "},");
}

void scheduler_on_ready(const cJSON *ready)
{
    if (!s_ok) return;
    const cJSON *sc = cJSON_GetObjectItemCaseSensitive(ready, "scheduling");
    s_active = cJSON_IsObject(sc) && strcmp(ctl_json_str(sc, "profile"), PROFILE) == 0;
    if (!s_active) {
        ESP_LOGW(TAG, "hub_ready khong chon profile %s - tam tat nhan lich (lich da luu van chay)", PROFILE);
        return;
    }
    const char *sid = ctl_json_str(sc, "state_id");
    if (sid[0] && strcasecmp(sid, s_state_id) != 0) {
        ESP_LOGW(TAG, "Server biet state_id %s, kho hien tai %s - server se doi soat", sid, s_state_id);
    }
    ESP_LOGI(TAG, "Lap lich: server chon %s (seq %u)", PROFILE, (unsigned)s_meta.mseq);
    flush_reports();
    s_last_resend_us = esp_timer_get_time();
}

void scheduler_tick(void)
{
    if (!s_ok) return;
    const int64_t now = now_local();
    if (now != SR_NONE) {   /* chua co gio chuan thi chua tao effect */
        for (int i = 0; i < MAX_SCHED; i++) {
            entry_t *e = s_e[i];
            if (e == NULL) continue;
            if (e->st.rstate == RS_ACTIVE && e->st.enabled) process_due(i, now);
            process_repeats(e);
        }
    }
    process_download();

    const int64_t t = esp_timer_get_time();
    if (t - s_last_resend_us > RESEND_US && control_channel_ready()) {
        s_last_resend_us = t;
        flush_reports();
    }
}

/* Marker inflight con lai sau mat dien: resolve unknown MOT lan, khong chay lai effect. */
static void resolve_inflight(int i)
{
    entry_t *e = s_e[i];
    const int64_t planned = e->st.inflight;
    ESP_LOGW(TAG, "Lich %d co marker inflight (mat dien giua chung) - bao unknown", i);
    report_t r;
    memset(&r, 0, sizeof(r));
    r.fired_ms = -1;
    r.result = R_UNKNOWN;
    e->st.inflight = SR_NONE;
    if (e->st.rstate != RS_ACTIVE) {
        save_rec(i);
        return;
    }
    finish_occurrence(i, planned, &r, true);
    queue_report(&r);
}

esp_err_t scheduler_init(void)
{
    esp_err_t err = nvs_flash_init_partition("sched_nvs");
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase_partition("sched_nvs");
        err = nvs_flash_init_partition("sched_nvs");
    }
    if (err == ESP_OK) err = nvs_open_from_partition("sched_nvs", "sched", NVS_READWRITE, &s_nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Khong mo duoc phan vung sched_nvs (%s) - tat lap lich", esp_err_to_name(err));
        return err;
    }
    if (sched_audio_init() != ESP_OK) {
        ESP_LOGE(TAG, "Thieu phan vung sched_audio - tat lap lich");
        return ESP_ERR_NOT_FOUND;
    }
    if (sched_rule_selftest() != 0) {
        ESP_LOGE(TAG, "Tu kiem tra luat lich SAI - van chay nhung can xem lai");
    }

    /* Kho lich: meta mat / schema cu -> xoa kho, state_id moi (server se doi soat) */
    size_t ml = sizeof(s_meta);
    if (nvs_get_blob(s_nvs, "meta", &s_meta, &ml) != ESP_OK || ml != sizeof(s_meta) ||
        s_meta.schema != SCHEMA) {
        ESP_LOGW(TAG, "Kho lich moi (chua co / schema cu) - tao state_id moi");
        nvs_erase_all(s_nvs);
        memset(&s_meta, 0, sizeof(s_meta));
        char u[CTL_UUID_LEN];
        vika_uuid4(u);
        sched_uuid_parse(u, s_meta.state_id);
        if (!save_meta()) {
            ESP_LOGE(TAG, "Khong ghi duoc meta lap lich - tat lap lich");
            return ESP_FAIL;
        }
    }
    sched_uuid_format(s_meta.state_id, s_state_id);

    int n = 0, nt = 0, nq = 0;
    for (int i = 0; i < MAX_SCHED; i++) {
        char k[8];
        key(k, 's', i);
        rec_t st;
        size_t len = sizeof(st);
        if (nvs_get_blob(s_nvs, k, &st, &len) != ESP_OK || len != sizeof(st) || st.schema != SCHEMA) {
            continue;
        }
        entry_t *e = calloc(1, sizeof(entry_t));
        if (e == NULL) {
            ESP_LOGE(TAG, "Het RAM khi nap lich %d", i);
            break;
        }
        e->st = st;
        if (st.rstate == RS_ACTIVE) {
            char *js = load_json(i);
            cJSON *s = js ? cJSON_Parse(js) : NULL;
            free(js);
            const char *derr = NULL;
            /* Khong kiem danh muc luc nap lai: danh muc co the chua co khi vua boot. */
            if (s == NULL || !decode_schedule(s, e, false, &derr)) {
                ESP_LOGE(TAG, "Cau hinh lich %d hong (%s) - danh dau completed de server doi soat", i,
                         derr ? derr : "json");
                e->st.rstate = RS_COMPLETED;
                e->st.cfg_sha[0] = 0;
            }
            cJSON_Delete(s);
            if (e->st.asset_state == AS_READY && !sched_audio_has(e->asset)) {
                e->st.asset_state = AS_PENDING;   /* o audio bi mat / hong */
            }
        }
        s_e[i] = e;
        recompute_next(e);
        if (e->st.rstate == RS_ACTIVE) n++; else nt++;
    }
    for (int i = 0; i < MAX_REPORTS; i++) {
        char k[8];
        key(k, 'q', i);
        report_t r;
        size_t len = sizeof(r);
        if (nvs_get_blob(s_nvs, k, &r, &len) == ESP_OK && len == sizeof(r) && r.schema == SCHEMA) {
            s_rep_used[i] = 1;
            if (r.seq > s_seq) s_seq = r.seq;
            nq++;
        }
    }
    s_ok = true;
    for (int i = 0; i < MAX_SCHED; i++) {
        if (s_e[i] && s_e[i]->st.inflight != SR_NONE) resolve_inflight(i);
    }
    ESP_LOGI(TAG, "Lap lich san sang: %d active, %d terminal, %d fired cho gui, state_id %s, seq %u",
             n, nt, nq, s_state_id, (unsigned)s_meta.mseq);
    return ESP_OK;
}
