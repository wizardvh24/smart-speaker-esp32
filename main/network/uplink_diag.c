#include "uplink_diag.h"

#include <stdio.h>
#include <string.h>
#include <time.h>
#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "lwip/tcpip.h"
#include "lwip/ip_addr.h"
#include "lwip/priv/tcp_priv.h"
#if CONFIG_DEVICE_CONTROL_ENABLE
#include "control_proto.h"
#endif

static const char *TAG = "UPDIAG";

#define UPLINK_DIAG_SERVER_PORT 8765
#define UPLINK_DIAG_SLOW_MS     500
#define UPLINK_DIAG_RECORDS     128

typedef struct {
    uint32_t t_ms;        /* uptime luc bat dau goi send_bin */
    uint32_t dur_us;      /* thoi gian send_bin */
    uint32_t seq;
    uint16_t pcm_bytes;
    uint16_t frame_bytes; /* gom header */
    int16_t  ret;         /* gia tri tra ve cua send_bin */
    uint16_t snd_buf;     /* send buffer con trong (byte) */
    uint16_t inflight;    /* byte da phat, chua ACK (snd_nxt - lastack) */
    uint16_t queued;      /* byte nam trong hang doi ESP, chua phat (snd_lbb - snd_nxt) */
    uint16_t cwnd;
    uint16_t peer_wnd;    /* cua so nhan server quang cao */
    uint8_t  nrtx;        /* so lan truyen lai cua segment dang cho */
    uint8_t  rto_ticks;   /* RTO, don vi 500 ms */
} diag_rec_t;

static diag_rec_t s_rec[UPLINK_DIAG_RECORDS];
static uint32_t   s_rec_count;              /* tong so lan goi trong luot */
static volatile struct tcp_pcb *s_pcb;      /* socket thoai (doc khong khoa, chi so vo huong) */
static uint16_t   s_local_port;
static char       s_session[40];
static bool       s_active, s_slow_logged, s_dumped;
static uint32_t   s_slow_count, s_max_dur_us, s_timeout_ms;

static void fmt_wall(char *out, size_t n)
{
#if CONFIG_DEVICE_CONTROL_ENABLE
    const int64_t ms = ctl_time_now_ms();
    if (ms > 0) {
        const time_t sec = (time_t)(ms / 1000);
        struct tm tm;
        gmtime_r(&sec, &tm);
        snprintf(out, n, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", tm.tm_year + 1900, tm.tm_mon + 1,
                 tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, (int)(ms % 1000));
        return;
    }
#endif
    snprintf(out, n, "chua-dong-bo-gio");
}

static int rssi_now(void)
{
    wifi_ap_record_t ap;
    return esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.rssi : 0;
}

/* --- chay trong tcpip thread --- */

/* session_ready vua den tren socket thoai -> socket toi server co tmr moi nhat. */
static void find_voice_pcb_cb(void *arg)
{
    (void)arg;
    struct tcp_pcb *best = NULL;
    for (struct tcp_pcb *p = tcp_active_pcbs; p != NULL; p = p->next) {
        if (p->remote_port != UPLINK_DIAG_SERVER_PORT) continue;
        if (best == NULL || (int32_t)(p->tmr - best->tmr) > 0) best = p;
    }
    s_pcb = best;
    if (best != NULL) {
        s_local_port = best->local_port;
        char lip[IPADDR_STRLEN_MAX], rip[IPADDR_STRLEN_MAX];
        ipaddr_ntoa_r(&best->local_ip, lip, sizeof(lip));
        ipaddr_ntoa_r(&best->remote_ip, rip, sizeof(rip));
        ESP_LOGW(TAG, "[socket thoai] local %s:%u -> %s:%u", lip, best->local_port, rip, best->remote_port);
    } else {
        ESP_LOGW(TAG, "[socket thoai] khong tim thay pcb toi cong %d", UPLINK_DIAG_SERVER_PORT);
    }
}

static void snapshot_all_cb(void *arg)
{
    const char *why = (const char *)arg;
    for (struct tcp_pcb *p = tcp_active_pcbs; p != NULL; p = p->next) {
        if (p->remote_port != UPLINK_DIAG_SERVER_PORT) continue;
        int unacked = 0, unsent = 0;
        for (struct tcp_seg *g = p->unacked; g; g = g->next) unacked++;
        for (struct tcp_seg *g = p->unsent; g; g = g->next) unsent++;
        ESP_LOGW(TAG, "[TCP %s] %s cong %u: cua_so_server=%u cwnd=%u snd_buf=%u "
                      "da_phat_chua_ack=%luB(%d seg) trong_hang_doi=%luB(%d seg) gui_lai=%u rto=%dms persist=%u",
                 why, p->local_port == s_local_port ? "THOAI" : "khac(control?)", p->local_port,
                 (unsigned)p->snd_wnd, (unsigned)p->cwnd, (unsigned)p->snd_buf,
                 (unsigned long)(p->snd_nxt - p->lastack), unacked,
                 (unsigned long)(p->snd_lbb - p->snd_nxt), unsent,
                 p->nrtx, p->rto * TCP_SLOW_INTERVAL, p->persist_backoff);
    }
}

/* --- API --- */

void uplink_diag_session_ready(const char *session_id)
{
    char wall[32];
    fmt_wall(wall, sizeof(wall));
    strlcpy(s_session, session_id ? session_id : "?", sizeof(s_session));
    s_rec_count = 0;
    s_slow_count = 0;
    s_max_dur_us = 0;
    s_slow_logged = false;
    s_dumped = false;
    s_pcb = NULL;
    s_local_port = 0;
    s_active = true;
    ESP_LOGW(TAG, "[session_ready] gio=%s uptime=%lums session_id=%s rssi=%d",
             wall, (unsigned long)(esp_timer_get_time() / 1000), s_session, rssi_now());
    tcpip_try_callback(find_voice_pcb_cb, NULL);
}

static void print_rec(uint32_t idx)
{
    const diag_rec_t *r = &s_rec[idx % UPLINK_DIAG_RECORDS];
    ESP_LOGW(TAG, "  t=%lums seq=%lu pcm=%u frame=%u ret=%d send=%lums | snd_buf=%u chua_ack=%u hang_doi=%u "
                  "cwnd=%u cua_so_server=%u gui_lai=%u rto=%ums",
             (unsigned long)r->t_ms, (unsigned long)r->seq, r->pcm_bytes, r->frame_bytes, r->ret,
             (unsigned long)(r->dur_us / 1000), r->snd_buf, r->inflight, r->queued, r->cwnd,
             r->peer_wnd, r->nrtx, (unsigned)r->rto_ticks * TCP_SLOW_INTERVAL);
}

static void print_last(uint32_t n)
{
    const uint32_t from = (s_rec_count > n) ? s_rec_count - n : 0;
    for (uint32_t i = from; i < s_rec_count; i++) print_rec(i);
}

void uplink_diag_send(uint32_t seq, uint32_t pcm_bytes, uint32_t frame_bytes,
                      int ret, int64_t t_start_us, int64_t t_end_us, uint32_t timeout_ms)
{
    if (!s_active) return;
    s_timeout_ms = timeout_ms;
    diag_rec_t *r = &s_rec[s_rec_count % UPLINK_DIAG_RECORDS];
    memset(r, 0, sizeof(*r));
    r->t_ms = (uint32_t)(t_start_us / 1000);
    r->dur_us = (uint32_t)(t_end_us - t_start_us);
    r->seq = seq;
    r->pcm_bytes = (uint16_t)pcm_bytes;
    r->frame_bytes = (uint16_t)frame_bytes;
    r->ret = (int16_t)(ret < -32768 ? -32768 : ret > 32767 ? 32767 : ret);
    /* Doc cac truong vo huong cua pcb khong khoa: co the lech nhau mot chut nhung
     * khong duyet danh sach nen khong the lam treo/crash. */
    struct tcp_pcb *p = (struct tcp_pcb *)s_pcb;
    if (p != NULL) {
        r->snd_buf = (uint16_t)p->snd_buf;
        r->inflight = (uint16_t)(p->snd_nxt - p->lastack);
        r->queued = (uint16_t)(p->snd_lbb - p->snd_nxt);
        r->cwnd = (uint16_t)p->cwnd;
        r->peer_wnd = (uint16_t)p->snd_wnd;
        r->nrtx = p->nrtx;
        r->rto_ticks = (uint8_t)(p->rto > 255 ? 255 : p->rto);
    }
    s_rec_count++;
    if (r->dur_us > s_max_dur_us) s_max_dur_us = r->dur_us;

    const bool slow = r->dur_us >= UPLINK_DIAG_SLOW_MS * 1000;
    if (slow) s_slow_count++;
    if (slow && !s_slow_logged) {
        s_slow_logged = true;
        char wall[32];
        fmt_wall(wall, sizeof(wall));
        ESP_LOGW(TAG, "[BAT DAU NGHEN] gio=%s session_id=%s seq=%lu send=%lums (timeout %lums) rssi=%d, 8 lan gui gan nhat:",
                 wall, s_session, (unsigned long)seq, (unsigned long)(r->dur_us / 1000),
                 (unsigned long)timeout_ms, rssi_now());
        print_last(8);
        tcpip_try_callback(snapshot_all_cb, (void *)"bat dau nghen");
    }
    if (ret <= 0) {
        uplink_diag_abort("send_bin loi/timeout");
    }
}

void uplink_diag_abort(const char *why)
{
    if (!s_active || s_dumped) return;
    s_dumped = true;
    char wall[32];
    fmt_wall(wall, sizeof(wall));
    const uint32_t n = s_rec_count < UPLINK_DIAG_RECORDS ? s_rec_count : UPLINK_DIAG_RECORDS;
    ESP_LOGW(TAG, "[LOI] %s: gio=%s session_id=%s local_port=%u rssi=%d timeout=%lums, %lu lan gui (in %lu lan cuoi):",
             why, wall, s_session, s_local_port, rssi_now(), (unsigned long)s_timeout_ms,
             (unsigned long)s_rec_count, (unsigned long)n);
    tcpip_try_callback(snapshot_all_cb, (void *)"luc loi");
    print_last(n);
}

void uplink_diag_session_end(const char *status)
{
    if (!s_active) return;
    s_active = false;
    s_pcb = NULL;
    ESP_LOGW(TAG, "[het luot] session_id=%s status=%s: %lu lan gui, %lu lan cham >= %d ms, cham nhat %lums",
             s_session, status ? status : "?", (unsigned long)s_rec_count, (unsigned long)s_slow_count,
             UPLINK_DIAG_SLOW_MS, (unsigned long)(s_max_dur_us / 1000));
}
