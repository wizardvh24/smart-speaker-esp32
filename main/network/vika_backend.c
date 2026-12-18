/*
 * Backend ServerVika - gateway /v1/voice.
 *
 * Kien truc: event handler cua WebSocket chi PARSE roi day su kien vao queue.
 * Moi logic phien va moi lan gui nam trong vika_session_task. Tranh lap lai loi
 * cua websocket_client.c cu (goi thang logic phien tu trong event task).
 *
 * Mot ket noi WS duoc giu mo lien tuc; moi luot thoai la mot phien rieng
 * (session_start ... session_end).
 */

#include "voice_backend.h"
#include "vika_protocol.h"
#include "vika_credentials.h"
#include "audio_output.h"
#include "voice_session.h"
#include "vika_kws_v2.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "esp_heap_caps.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "esp_websocket_client.h"
#include "cJSON.h"
#include "sdkconfig.h"
#include "esp_timer.h"
#include "uplink_diag.h"
#include "lwip/tcpip.h"
#include "lwip/priv/tcp_priv.h"

/*
 * Chan doan uplink nghen: in trang thai TCP cua cac ket noi toi cong server.
 *   cua_so_server = 0 (va persist > 0)  -> server ngung doc (loi phia server)
 *   gui_lai > 0 / rto lon                -> mat goi tren duong WiFi/mang
 * Chay trong tcpip thread nen doc tcp_active_pcbs an toan. Chi in khi co nghen.
 *
 * Da do 16/12: cua_so_server=65535, gui_lai=1, cwnd=1440, rto=3000 ms -> mat
 * goi, server van doc binh thuong.
 */
static volatile uint32_t s_dbg_send_max_us;
#define VIKA_AUDIO_SEND_TIMEOUT_MS CONFIG_VIKA_AUDIO_SEND_TIMEOUT_MS
static void tcp_dbg_cb(void *arg)
{
    const char *why = (const char *)arg;
    for (struct tcp_pcb *p = tcp_active_pcbs; p != NULL; p = p->next) {
        if (p->remote_port != 8765) continue;
        int unacked = 0, unsent = 0;
        for (struct tcp_seg *g = p->unacked; g; g = g->next) unacked++;
        for (struct tcp_seg *g = p->unsent; g; g = g->next) unsent++;
        ESP_LOGW("TCP", "[%s] cong %u: cua_so_server=%u cwnd=%u cho_ack=%d chua_gui=%d gui_lai=%u rto=%dms persist=%u send_cham_nhat=%lums",
                 why, p->local_port, (unsigned)p->snd_wnd, (unsigned)p->cwnd, unacked, unsent,
                 p->nrtx, p->rto * TCP_SLOW_INTERVAL, p->persist_backoff,
                 (unsigned long)(s_dbg_send_max_us / 1000));
    }
    s_dbg_send_max_us = 0;
}
static void tcp_dbg(const char *why)
{
    tcpip_try_callback(tcp_dbg_cb, (void *)why);
}

#if !defined(VIKA_DEVICE_TOKEN) || !defined(VIKA_DEVICE_ID)
#error "Thieu main/network/vika_credentials.h - copy tu vika_credentials.h.example roi dien ID/token"
#endif

static const char *TAG = "vika_be";

/* ---------------------------------------------------------------- trang thai */

typedef enum {
    ST_IDLE = 0,
    ST_WAIT_READY,
    ST_STREAMING,
    ST_WAIT_RESPONSE,
    ST_PLAYING,
    ST_CANCELLING,     /* da gui cancel, cho session_end; bo moi su kien khac cua phien */
} vika_state_t;

typedef enum {
    EV_SESSION_READY = 0,
    EV_INPUT_STOP,
    EV_RESPONSE_START,
    EV_RESPONSE_END,
    EV_ERROR,
    EV_SESSION_END,
    EV_PLAYBACK_DONE,
    EV_DISCONNECTED,
} vika_ev_type_t;

typedef struct {
    vika_ev_type_t type;
    char           response_id[VIKA_UUID_LEN];
    char           reason[40];
    char           status[24];
    uint32_t       total_samples;
    uint32_t       played_bytes;
    uint32_t       notice_samples;
    bool           fatal;
} vika_ev_t;

#define READY_BIT   BIT0
#define FAIL_BIT    BIT1
#define IDLE_BIT    BIT2   /* khong co phien nao (sau session_end / loi / mat ket noi) */

static esp_websocket_client_handle_t s_client   = NULL;
static QueueHandle_t                 s_ev_queue = NULL;
static EventGroupHandle_t            s_ready_eg = NULL;
static TaskHandle_t                  s_task     = NULL;

static volatile bool         s_connected = false;
static volatile vika_state_t s_state     = ST_IDLE;

/* Phien hien tai. s_session_id duoc doc trong task WebSocket (loc su kien /
 * frame den muon cua phien da huy) va ghi o begin_turn -> bao ve bang spinlock. */
static portMUX_TYPE s_sid_mux = portMUX_INITIALIZER_UNLOCKED;
static char     s_session_id[VIKA_UUID_LEN];
static uint32_t s_notice_samples;    /* so mau cau bao cho o dau stream 2 */
static char     s_response_id[VIKA_UUID_LEN];
static uint32_t s_tx_seq;            /* seq frame ke tiep cua stream 1 */
static uint32_t s_tx_samples;        /* tong mau da gui len */
static uint32_t s_rx_samples;        /* tong mau da nhan o stream 2 */
static uint32_t s_rx_expected;       /* total_samples tu response_end */
static uint32_t s_rx_next_seq;       /* seq ke tiep mong doi cua stream 2 */

/*
 * Hai buffer 8 KB nay KHONG duoc de static: .bss chiem SRAM noi ngay tu luc
 * boot, truoc ca khi WiFi khoi dong, va lam WiFi khong cap phat duoc frame
 * (log "wifi:m f auth", reason=2). Cap phat trong voice_backend_init(), ham
 * nay chay SAU khi WiFi da ket noi.
 */
static uint8_t *s_tx_frame = NULL;   /* dong frame gui len: header JSON + PCM */
static uint8_t *s_rx_buf   = NULL;   /* ghep lai message WebSocket bi phan manh */
/* Do lon buffer that su can - KHONG phai tran 8192 cua giao thuc: SRAM khong du
 * (thieu RAM trong luot thoai lam WiFi gui cham, mat ca giay cau hoi).
 *   TX: frame mic lon nhat = header JSON (~150 B) + 2560 B PCM ~ 2.8 KB
 *   RX: frame stream 2 ~ 2.8 KB; su kien JSON vai tram byte. Lon hon thi bo + log. */
#define VIKA_TX_FRAME_BYTES 3072
#define VIKA_RX_BUF_BYTES   4096
static size_t  s_rx_len;
static int     s_rx_opcode;

/* ------------------------------------------------------------ gui su kien */

static int send_text_event(const char *json, int len)
{
    if (s_client == NULL || !s_connected) {
        return -1;
    }
    if (len > VIKA_MAX_MESSAGE_BYTES) {
        ESP_LOGE(TAG, "Event JSON %d byte vuot tran %d", len, VIKA_MAX_MESSAGE_BYTES);
        return -1;
    }
    return esp_websocket_client_send_text(s_client, json, len, pdMS_TO_TICKS(3000));
}

static const char *end_reason_str(voice_end_reason_t r)
{
    switch (r) {
        case VOICE_END_SILENCE:   return "silence";
        case VOICE_END_NO_SPEECH: return "no_speech";
        case VOICE_END_LIMIT:     return "limit";
        default:                  return "manual";
    }
}

static esp_err_t send_session_start(float wake_score, uint32_t pre_roll_samples)
{
    char event_id[VIKA_UUID_LEN];
    vika_uuid4(event_id);

    if (wake_score < 0.0f) wake_score = 0.0f;
    if (wake_score > 1.0f) wake_score = 1.0f;

    const char *model = vika_v2_model_name();
    if (model == NULL || model[0] == 0) {
        model = CONFIG_VIKA_WAKE_MODEL_VERSION;
    }

    char buf[768];
    int n = snprintf(buf, sizeof(buf),
        "{\"v\":%d,\"type\":\"session_start\",\"session_id\":\"%s\",\"event_id\":\"%s\","
        "\"device_id\":\"%s\",\"wake_model_version\":\"%s\",\"wake_score\":%.4f,"
        "\"pre_roll_samples\":%u,\"wake_sample_index\":%u,"
        "\"input_format\":{\"encoding\":\"pcm_s16le\",\"sample_rate\":16000,\"channels\":1},"
        "\"output_format\":{\"encoding\":\"pcm_s16le\",\"sample_rate\":16000,\"channels\":1}}",
        VIKA_PROTO_VERSION, s_session_id, event_id,
        VIKA_DEVICE_ID, model, (double)wake_score,
        (unsigned)pre_roll_samples, (unsigned)pre_roll_samples);

    if (n <= 0 || n >= (int)sizeof(buf)) {
        return ESP_ERR_INVALID_SIZE;
    }
    return (send_text_event(buf, n) > 0) ? ESP_OK : ESP_FAIL;
}

static esp_err_t send_input_end(voice_end_reason_t reason)
{
    char event_id[VIKA_UUID_LEN];
    vika_uuid4(event_id);

    /* Khong gui duoc mau nao: giao thuc yeu cau final_seq = -1, total_samples = 0 */
    const long     final_seq = (s_tx_seq == 0) ? -1L : (long)(s_tx_seq - 1u);
    const unsigned total     = (s_tx_seq == 0) ? 0u  : (unsigned)s_tx_samples;

    char buf[320];
    int n = snprintf(buf, sizeof(buf),
        "{\"v\":%d,\"type\":\"input_end\",\"session_id\":\"%s\",\"event_id\":\"%s\","
        "\"final_seq\":%ld,\"total_samples\":%u,\"reason\":\"%s\"}",
        VIKA_PROTO_VERSION, s_session_id, event_id,
        final_seq, total, end_reason_str(reason));

    if (n <= 0 || n >= (int)sizeof(buf)) {
        return ESP_ERR_INVALID_SIZE;
    }
    ESP_LOGI(TAG, "-> input_end (final_seq=%ld, total_samples=%u, reason=%s)",
             final_seq, total, end_reason_str(reason));
    return (send_text_event(buf, n) > 0) ? ESP_OK : ESP_FAIL;
}

static esp_err_t send_playback_complete(uint32_t played_samples)
{
    char event_id[VIKA_UUID_LEN];
    vika_uuid4(event_id);

    char buf[320];
    int n = snprintf(buf, sizeof(buf),
        "{\"v\":%d,\"type\":\"playback_complete\",\"session_id\":\"%s\",\"event_id\":\"%s\","
        "\"response_id\":\"%s\",\"played_samples\":%u}",
        VIKA_PROTO_VERSION, s_session_id, event_id, s_response_id,
        (unsigned)played_samples);

    if (n <= 0 || n >= (int)sizeof(buf)) {
        return ESP_ERR_INVALID_SIZE;
    }
    ESP_LOGI(TAG, "-> playback_complete (played_samples=%u)", (unsigned)played_samples);
    return (send_text_event(buf, n) > 0) ? ESP_OK : ESP_FAIL;
}

static esp_err_t send_cancel(const char *reason)
{
    char event_id[VIKA_UUID_LEN];
    vika_uuid4(event_id);

    const char *r = (reason != NULL && reason[0] != 0) ? reason : "user_cancel";

    char buf[320];
    int n = snprintf(buf, sizeof(buf),
        "{\"v\":%d,\"type\":\"cancel\",\"session_id\":\"%s\",\"event_id\":\"%s\",\"reason\":\"%s\"}",
        VIKA_PROTO_VERSION, s_session_id, event_id, r);

    if (n <= 0 || n >= (int)sizeof(buf)) {
        return ESP_ERR_INVALID_SIZE;
    }
    ESP_LOGI(TAG, "-> cancel (reason=%s)", r);
    return (send_text_event(buf, n) > 0) ? ESP_OK : ESP_FAIL;
}

/* ------------------------------------------------------- parse message vao */

static void post_event(const vika_ev_t *ev)
{
    if (s_ev_queue != NULL) {
        xQueueSend(s_ev_queue, ev, 0);
    }
}

static bool is_current_session(const char *sid)
{
    portENTER_CRITICAL(&s_sid_mux);
    const bool same = (strncmp(sid, s_session_id, VIKA_UUID_LEN) == 0);
    portEXIT_CRITICAL(&s_sid_mux);
    return same;
}

static void handle_text_message(const char *data, size_t len)
{
    cJSON *root = cJSON_ParseWithLength(data, len);
    if (root == NULL) {
        ESP_LOGW(TAG, "Message text khong phai JSON hop le");
        return;
    }

    const cJSON *type = cJSON_GetObjectItemCaseSensitive(root, "type");
    if (!cJSON_IsString(type) || type->valuestring == NULL) {
        cJSON_Delete(root);
        return;
    }

    vika_ev_t ev;
    memset(&ev, 0, sizeof(ev));
    const char *t = type->valuestring;

    /* Su kien den muon cua phien da huy KHONG duoc dieu khien phien moi
     * (protocol.html: "Callback den muon cua luot da huy..."). */
    const cJSON *sid = cJSON_GetObjectItemCaseSensitive(root, "session_id");
    if (cJSON_IsString(sid) && sid->valuestring && !is_current_session(sid->valuestring)) {
        ESP_LOGW(TAG, "Bo qua '%s' cua session cu %.8s", t, sid->valuestring);
        cJSON_Delete(root);
        return;
    }

    if (strcmp(t, "session_ready") == 0) {
        ESP_LOGI(TAG, "<- session_ready");
        uplink_diag_session_ready(s_session_id);
        ev.type = EV_SESSION_READY;
        post_event(&ev);

    } else if (strcmp(t, "input_stop") == 0) {
        const cJSON *r = cJSON_GetObjectItemCaseSensitive(root, "reason");
        if (cJSON_IsString(r) && r->valuestring) {
            strlcpy(ev.reason, r->valuestring, sizeof(ev.reason));
        }
        ESP_LOGI(TAG, "<- input_stop (reason=%s)", ev.reason);
        ev.type = EV_INPUT_STOP;
        post_event(&ev);

    } else if (strcmp(t, "response_start") == 0) {
        const cJSON *rid = cJSON_GetObjectItemCaseSensitive(root, "response_id");
        const cJSON *ck  = cJSON_GetObjectItemCaseSensitive(root, "content_kind");
        const cJSON *ns  = cJSON_GetObjectItemCaseSensitive(root, "notice_samples");
        if (cJSON_IsString(rid) && rid->valuestring) {
            strlcpy(ev.response_id, rid->valuestring, sizeof(ev.response_id));
        }
        ESP_LOGI(TAG, "<- response_start (id=%s, kind=%s, notice_samples=%u)",
                 ev.response_id,
                 (cJSON_IsString(ck) && ck->valuestring) ? ck->valuestring : "reply",
                 cJSON_IsNumber(ns) ? (unsigned)ns->valuedouble : 0u);
        ev.notice_samples = cJSON_IsNumber(ns) ? (uint32_t)ns->valuedouble : 0u;
        ev.type = EV_RESPONSE_START;
        post_event(&ev);

    } else if (strcmp(t, "response_end") == 0) {
        const cJSON *rid = cJSON_GetObjectItemCaseSensitive(root, "response_id");
        const cJSON *ts  = cJSON_GetObjectItemCaseSensitive(root, "total_samples");
        if (cJSON_IsString(rid) && rid->valuestring) {
            strlcpy(ev.response_id, rid->valuestring, sizeof(ev.response_id));
        }
        ev.total_samples = cJSON_IsNumber(ts) ? (uint32_t)ts->valuedouble : 0u;
        ESP_LOGI(TAG, "<- response_end (total_samples=%u)", (unsigned)ev.total_samples);
        ev.type = EV_RESPONSE_END;
        post_event(&ev);

    } else if (strcmp(t, "error") == 0) {
        const cJSON *code  = cJSON_GetObjectItemCaseSensitive(root, "code");
        const cJSON *fatal = cJSON_GetObjectItemCaseSensitive(root, "fatal");
        const cJSON *msg   = cJSON_GetObjectItemCaseSensitive(root, "message");
        if (cJSON_IsString(code) && code->valuestring) {
            strlcpy(ev.reason, code->valuestring, sizeof(ev.reason));
        }
        ev.fatal = cJSON_IsTrue(fatal);
        ESP_LOGE(TAG, "<- error code=%s fatal=%d msg=%s",
                 ev.reason, (int)ev.fatal,
                 (cJSON_IsString(msg) && msg->valuestring) ? msg->valuestring : "");
        ev.type = EV_ERROR;
        post_event(&ev);

    } else if (strcmp(t, "session_end") == 0) {
        const cJSON *st = cJSON_GetObjectItemCaseSensitive(root, "status");
        if (cJSON_IsString(st) && st->valuestring) {
            strlcpy(ev.status, st->valuestring, sizeof(ev.status));
        }
        ESP_LOGI(TAG, "<- session_end (status=%s)", ev.status);
        ev.type = EV_SESSION_END;
        post_event(&ev);

    } else {
        /* asr_result / answer_result / pipeline_stage la mo rong cua dashboard */
        ESP_LOGD(TAG, "<- bo qua event '%s'", t);
    }

    cJSON_Delete(root);
}

static void handle_binary_message(const uint8_t *data, size_t len)
{
    vika_frame_hdr_t hdr;
    const uint8_t *pcm = NULL;
    size_t pcm_bytes = 0;

    if (vika_unpack_audio_frame(data, len, &hdr, &pcm, &pcm_bytes) != ESP_OK) {
        ESP_LOGW(TAG, "Bo qua frame nhi phan hong (%u byte)", (unsigned)len);
        return;
    }
    if (hdr.stream_id != VIKA_STREAM_OUTPUT) {
        ESP_LOGW(TAG, "Frame stream_id=%u khong phai stream ra", (unsigned)hdr.stream_id);
        return;
    }
    /* Audio cua phien da huy (server chua kip dung) hoac khi khong co phien: bo. */
    if (s_state == ST_CANCELLING || s_state == ST_IDLE || !is_current_session(hdr.session_id)) {
        static uint32_t s_dropped_frames;
        if ((s_dropped_frames++ % 50) == 0) {
            ESP_LOGW(TAG, "Bo frame audio cua session cu/da huy (%lu frame)",
                     (unsigned long)s_dropped_frames);
        }
        return;
    }
    if (hdr.seq != s_rx_next_seq) {
        ESP_LOGE(TAG, "Frame ra sai thu tu: cho seq=%u, nhan seq=%u",
                 (unsigned)s_rx_next_seq, (unsigned)hdr.seq);
    }
    s_rx_next_seq = hdr.seq + 1u;
    s_rx_samples += hdr.sample_count;

    audio_output_write(pcm, pcm_bytes);
}

/* --------------------------------------------------------- event WebSocket */

static void ws_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    (void)arg;
    (void)base;
    esp_websocket_event_data_t *d = (esp_websocket_event_data_t *)event_data;

    switch (event_id) {
    case WEBSOCKET_EVENT_CONNECTED:
        ESP_LOGI(TAG, "Da ket noi gateway %s", VIKA_GATEWAY_URI);
        s_connected = true;
        s_rx_len = 0;
        break;

    case WEBSOCKET_EVENT_DISCONNECTED: {
        ESP_LOGW(TAG, "Mat ket noi gateway");
        s_connected = false;
        s_rx_len = 0;
        vika_ev_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = EV_DISCONNECTED;
        post_event(&ev);
        break;
    }

    case WEBSOCKET_EVENT_DATA: {
        if (s_rx_buf == NULL) {
            break;
        }
        if (d->op_code == 0x08) {           /* close */
            ESP_LOGW(TAG, "Server dong ket noi");
            break;
        }
        if (d->op_code == 0x09 || d->op_code == 0x0A) {  /* ping / pong */
            break;
        }
        if (d->data_len == 0 && d->payload_len == 0) {
            break;
        }

        /* Ghep lai neu message bi chia thanh nhieu event */
        if (d->payload_offset == 0) {
            s_rx_len = 0;
            if (d->op_code != 0x00) {
                s_rx_opcode = d->op_code;
            }
        }
        if (s_rx_len + d->data_len > VIKA_RX_BUF_BYTES) {
            ESP_LOGE(TAG, "Message %u byte vuot tran %u - bo qua",
                     (unsigned)(s_rx_len + d->data_len), (unsigned)VIKA_RX_BUF_BYTES);
            s_rx_len = 0;
            break;
        }
        memcpy(s_rx_buf + s_rx_len, d->data_ptr, d->data_len);
        s_rx_len += d->data_len;

        /* Chua du mot message hoan chinh thi doi tiep */
        if (d->payload_len > 0 && s_rx_len < (size_t)d->payload_len) {
            break;
        }

        if (s_rx_opcode == 0x01) {
            handle_text_message((const char *)s_rx_buf, s_rx_len);
        } else if (s_rx_opcode == 0x02) {
            handle_binary_message(s_rx_buf, s_rx_len);
        }
        s_rx_len = 0;
        break;
    }

    case WEBSOCKET_EVENT_ERROR: {
        tcp_dbg("loi ws");
        /* Ma HTTP cua handshake cho biet chinh xac vi sao gateway tu choi.
         * Thu vien chi log "Sec-WebSocket-Accept not found" va vut body.
         * Thu vien khong danh dau loi handshake va GIU ma cua lan handshake that
         * bai truoc do, nen: loi luc DANG co ket noi = loi mang (bo qua ma cu);
         * loi luc chua ket noi = handshake, ma HTTP la cua lan nay. */
        const bool mid_session = s_connected;
        const int http = (!mid_session && d != NULL) ? d->error_handle.esp_ws_handshake_status_code : 0;
        switch (http) {
        case 0:
            ESP_LOGE(TAG, "Loi WebSocket %s",
                     mid_session ? "giua ket noi: gui/nhan bi treo (mang/TCP, xem log TCP) - khong phai server tu choi"
                                 : "khi ket noi: khong toi duoc server (mang/TCP, khong co phan hoi HTTP)");
            break;
        case 401:
            ESP_LOGE(TAG, "Gateway tu choi: 401 - token sai hoac thieu header Bearer. "
                          "Kiem tra VIKA_DEVICE_TOKEN, hoac token da bi rotate tren dashboard.");
            break;
        case 404:
            ESP_LOGE(TAG, "Gateway tu choi: 404 - sai duong dan, VIKA_GATEWAY_URI phai ket thuc bang /v1/voice");
            break;
        case 503:
            ESP_LOGE(TAG, "Gateway tu choi: 503 - server het cho ket noi, chua ready, hoac "
                          "device '%s' dang co mot ket noi khac mo. Loi PHIA SERVER: "
                          "xem /healthz va muc Thiet bi tren dashboard.", VIKA_DEVICE_ID);
            break;
        default:
            ESP_LOGE(TAG, "Gateway tu choi handshake: HTTP %d", http);
            break;
        }
        break;
    }

    default:
        break;
    }
}

/* ------------------------------------------------- callback phat xong audio */

static void playback_done_cb(uint32_t played_bytes, void *ctx)
{
    (void)ctx;
    vika_ev_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = EV_PLAYBACK_DONE;
    ev.played_bytes = played_bytes;
    post_event(&ev);
}

/* ------------------------------------------------------ task state machine */

/* Do SRAM thap nhat TRONG moi luot (tu session_start toi luc phien ket thuc):
 * so do quyet dinh con du cho WiFi/TCP hay khong - do luc ranh thi khong thay. */
static bool s_mem_monitoring;

static void turn_mem_monitor_start(void)
{
    if (!s_mem_monitoring && heap_caps_monitor_local_minimum_free_size_start() == ESP_OK) {
        s_mem_monitoring = true;
    }
}

static void turn_mem_monitor_stop(void)
{
    if (!s_mem_monitoring) {
        return;
    }
    const size_t min_free = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    heap_caps_monitor_local_minimum_free_size_stop();
    s_mem_monitoring = false;
    if (min_free < 12 * 1024) {
        ESP_LOGW(TAG, "SRAM thap nhat trong luot: %u KB - QUA THAP (WiFi co the gui cham)",
                 (unsigned)(min_free / 1024));
    } else {
        ESP_LOGI(TAG, "SRAM thap nhat trong luot: %u KB", (unsigned)(min_free / 1024));
    }
}

static void finish_turn(void)
{
    turn_mem_monitor_stop();
    s_state = ST_IDLE;
    s_response_id[0] = 0;
    s_notice_samples = 0;
    xEventGroupSetBits(s_ready_eg, IDLE_BIT);
}

static void vika_session_task(void *arg)
{
    (void)arg;
    vika_ev_t ev;

    while (1) {
        if (xQueueReceive(s_ev_queue, &ev, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        /* Dang huy: chi cho session_end / loi / mat ket noi ket thuc phien. Khong
         * mo loa cho response_start muon, khong gui playback_complete. */
        if (s_state == ST_CANCELLING && ev.type != EV_SESSION_END &&
            ev.type != EV_ERROR && ev.type != EV_DISCONNECTED) {
            ESP_LOGD(TAG, "Dang huy - bo su kien %d", (int)ev.type);
            continue;
        }

        switch (ev.type) {

        case EV_SESSION_READY:
            if (s_state == ST_WAIT_READY) {
                s_state = ST_STREAMING;
                xEventGroupSetBits(s_ready_eg, READY_BIT);
            }
            break;

        case EV_INPUT_STOP: {
            /* Dung thu, nhung mic_send_task van phai drain roi gui input_end */
            if (s_state != ST_STREAMING) {
                break;
            }
            voice_end_reason_t r = VOICE_END_SILENCE;
            if (strcmp(ev.reason, "no_speech") == 0) {
                r = VOICE_END_NO_SPEECH;
            } else if (strcmp(ev.reason, "limit") == 0) {
                r = VOICE_END_LIMIT;
            }
            ESP_LOGI(TAG, "Server yeu cau dung thu (reason=%s) - ket thuc ghi am", ev.reason);
            voice_session_stop_streaming_reason(r);
            break;
        }

        case EV_RESPONSE_START:
            strlcpy(s_response_id, ev.response_id, sizeof(s_response_id));
            s_notice_samples = ev.notice_samples;
            s_rx_samples  = 0;
            s_rx_next_seq = 0;
            s_rx_expected = 0;
            s_state = ST_PLAYING;
            audio_output_set_done_cb(playback_done_cb, NULL);
            audio_output_start(0);
            break;

        case EV_RESPONSE_END:
            s_rx_expected = ev.total_samples;
            if (s_rx_samples != s_rx_expected) {
                ESP_LOGE(TAG, "Nhan %u mau nhung response_end bao %u",
                         (unsigned)s_rx_samples, (unsigned)s_rx_expected);
            }
            /* Danh dau het luong; player task xa not roi goi playback_done_cb */
            audio_output_stop();
            break;

        case EV_PLAYBACK_DONE: {
            if (s_state != ST_PLAYING) {
                break;  /* tieng ting / chime, khong phai audio tra loi */
            }
            const uint32_t played_samples = ev.played_bytes / 2u;

            audio_output_stats_t st;
            audio_output_get_stats(&st);
            if (st.dropped_bytes > 0) {
                ESP_LOGE(TAG, "Da rot %lu byte audio - played_samples se khong khop!",
                         (unsigned long)st.dropped_bytes);
            }
            if (s_rx_expected > 0 && played_samples != s_rx_expected) {
                ESP_LOGE(TAG, "played_samples=%u khac total_samples=%u cua server",
                         (unsigned)played_samples, (unsigned)s_rx_expected);
            }
            send_playback_complete(played_samples);
            break;
        }

        case EV_ERROR:
            if (ev.fatal || s_state == ST_CANCELLING) {
                ESP_LOGE(TAG, "Loi fatal - ket thuc luot");
                audio_output_stop();
                finish_turn();
                xEventGroupSetBits(s_ready_eg, FAIL_BIT);
            }
            break;

        case EV_SESSION_END:
            ESP_LOGI(TAG, "Luot ket thuc, status=%s", ev.status);
            uplink_diag_session_end(ev.status);
            finish_turn();
            break;

        case EV_DISCONNECTED:
            if (s_state != ST_IDLE) {
                ESP_LOGW(TAG, "Mat ket noi giua luot - huy luot");
                uplink_diag_abort("mat ket noi giua luot");
                uplink_diag_session_end("mat_ket_noi");
                audio_output_stop();
                finish_turn();
                xEventGroupSetBits(s_ready_eg, FAIL_BIT);
            }
            break;

        default:
            break;
        }
    }
}

/* ------------------------------------------------------------- API backend */

esp_err_t voice_backend_init(void)
{
    if (s_client != NULL) {
        return ESP_OK;
    }

    if (strcmp(VIKA_DEVICE_TOKEN, "REPLACE_WITH_DEVICE_TOKEN") == 0) {
        ESP_LOGE(TAG, "==================================================");
        ESP_LOGE(TAG, " Device token van la gia tri mau!");
        ESP_LOGE(TAG, " Sua main/network/vika_credentials.h truoc khi flash.");
        ESP_LOGE(TAG, " Gateway se tra 401 khi mo /v1/voice.");
        ESP_LOGE(TAG, "==================================================");
    }

    s_tx_frame = heap_caps_malloc(VIKA_TX_FRAME_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s_rx_buf   = heap_caps_malloc(VIKA_RX_BUF_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (s_tx_frame == NULL || s_rx_buf == NULL) {
        ESP_LOGE(TAG, "Khong cap phat duoc buffer TX %d + RX %d byte (free=%u)",
                 VIKA_TX_FRAME_BYTES, VIKA_RX_BUF_BYTES,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        free(s_tx_frame);
        free(s_rx_buf);
        s_tx_frame = s_rx_buf = NULL;
        return ESP_ERR_NO_MEM;
    }

    s_ev_queue = xQueueCreate(16, sizeof(vika_ev_t));
    s_ready_eg = xEventGroupCreate();
    if (s_ev_queue == NULL || s_ready_eg == NULL) {
        ESP_LOGE(TAG, "Khong cap phat duoc queue/event group");
        return ESP_ERR_NO_MEM;
    }
    xEventGroupSetBits(s_ready_eg, IDLE_BIT);

    /* Phai la static: esp_websocket_client giu con tro nay toi luc handshake. */
    static char auth_header[320];
    snprintf(auth_header, sizeof(auth_header),
             "Authorization: Bearer %s\r\n", VIKA_DEVICE_TOKEN);

    esp_websocket_client_config_t cfg = {
        .uri                  = VIKA_GATEWAY_URI,
        .headers              = auth_header,
        .buffer_size          = CONFIG_VIKA_WS_BUFFER_SIZE,
        .network_timeout_ms   = 10000,
        .reconnect_timeout_ms = 5000,
        .ping_interval_sec    = 20,
        .task_stack           = 6144,
    };

    s_client = esp_websocket_client_init(&cfg);
    if (s_client == NULL) {
        ESP_LOGE(TAG, "esp_websocket_client_init that bai");
        return ESP_FAIL;
    }

    esp_websocket_register_events(s_client, WEBSOCKET_EVENT_ANY, ws_event_handler, NULL);

    if (xTaskCreate(vika_session_task, "vika_session", 4096, NULL, 5, &s_task) != pdPASS) {
        ESP_LOGE(TAG, "Khong tao duoc vika_session task");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Backend ServerVika san sang (device_id=%s, uri=%s)",
             VIKA_DEVICE_ID, VIKA_GATEWAY_URI);
    return ESP_OK;
}

esp_err_t voice_backend_start(void)
{
    if (s_client == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    return esp_websocket_client_start(s_client);
}

bool voice_backend_is_connected(void)
{
    return s_connected;
}

esp_err_t voice_backend_begin_turn(float wake_score, uint32_t pre_roll_samples)
{
    if (!s_connected) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_state != ST_IDLE) {
        /* Khong mo phien chong len phien chua ket thuc (server se tu choi). Ben
         * goi phai cancel + voice_backend_wait_idle() truoc. */
        ESP_LOGE(TAG, "begin_turn khi phien cu chua ket thuc (state=%d)", (int)s_state);
        return ESP_ERR_INVALID_STATE;
    }
    if (pre_roll_samples > VIKA_MAX_PREROLL_SAMPLES) {
        ESP_LOGW(TAG, "pre_roll %u vuot tran %d - cat bot",
                 (unsigned)pre_roll_samples, VIKA_MAX_PREROLL_SAMPLES);
        pre_roll_samples = VIKA_MAX_PREROLL_SAMPLES;
    }

    char sid[VIKA_UUID_LEN];
    vika_uuid4(sid);
    portENTER_CRITICAL(&s_sid_mux);
    memcpy(s_session_id, sid, sizeof(s_session_id));
    portEXIT_CRITICAL(&s_sid_mux);
    s_notice_samples = 0;
    s_tx_seq      = 0;
    s_tx_samples  = 0;
    s_rx_samples  = 0;
    s_rx_next_seq = 0;
    s_rx_expected = 0;
    s_state       = ST_WAIT_READY;

    xEventGroupClearBits(s_ready_eg, READY_BIT | FAIL_BIT | IDLE_BIT);
    turn_mem_monitor_start();

    ESP_LOGI(TAG, "-> session_start (session_id=%s, wake_score=%.3f, pre_roll=%u)",
             s_session_id, (double)wake_score, (unsigned)pre_roll_samples);

    esp_err_t err = send_session_start(wake_score, pre_roll_samples);
    if (err != ESP_OK) {
        finish_turn();
    }
    return err;
}

esp_err_t voice_backend_wait_ready(uint32_t timeout_ms)
{
    EventBits_t bits = xEventGroupWaitBits(s_ready_eg, READY_BIT | FAIL_BIT,
                                           pdFALSE, pdFALSE,
                                           pdMS_TO_TICKS(timeout_ms));
    if (bits & READY_BIT) {
        return ESP_OK;
    }
    if (bits & FAIL_BIT) {
        return ESP_FAIL;
    }
    ESP_LOGE(TAG, "Qua %u ms van chua co session_ready", (unsigned)timeout_ms);
    send_cancel("ready_timeout");
    finish_turn();
    return ESP_ERR_TIMEOUT;
}

int voice_backend_send_audio(const uint8_t *pcm, size_t len)
{
    if (!s_connected || s_client == NULL || s_tx_frame == NULL) {
        return -1;
    }
    if (s_state != ST_STREAMING) {
        return -1;   /* phien da huy / chua ready: khong gui PCM */
    }
    if (len == 0 || (len & 1U) != 0) {
        ESP_LOGW(TAG, "Bo qua chunk %u byte (phai la so chan)", (unsigned)len);
        return -1;
    }
    if (len > VIKA_MAX_FRAME_PCM_BYTES) {
        ESP_LOGE(TAG, "Chunk %u byte vuot tran mot frame (%d)",
                 (unsigned)len, VIKA_MAX_FRAME_PCM_BYTES);
        return -1;
    }

    const uint32_t samples = (uint32_t)(len / 2u);
    if (s_tx_samples + samples > VIKA_MAX_INPUT_SAMPLES) {
        ESP_LOGW(TAG, "Da cham tran %d mau cho mot luot - ngung gui",
                 VIKA_MAX_INPUT_SAMPLES);
        return -1;
    }

    int frame_len = vika_pack_audio_frame(s_tx_frame, VIKA_TX_FRAME_BYTES,
                                          s_session_id, VIKA_STREAM_INPUT,
                                          s_tx_seq, s_tx_samples, pcm, len);
    if (frame_len <= 0) {
        ESP_LOGE(TAG, "Dong frame that bai (%u byte PCM)", (unsigned)len);
        return -1;
    }

    const int64_t t0 = esp_timer_get_time();
    /* Xem Kconfig VIKA_AUDIO_SEND_TIMEOUT_MS. */
    int sent = esp_websocket_client_send_bin(s_client, (const char *)s_tx_frame,
                                             frame_len, pdMS_TO_TICKS(VIKA_AUDIO_SEND_TIMEOUT_MS));
    {
        static int64_t s_dbg_last_us;
        const int64_t now = esp_timer_get_time();
        uplink_diag_send(s_tx_seq, (uint32_t)len, (uint32_t)frame_len, sent,
                         t0, now, VIKA_AUDIO_SEND_TIMEOUT_MS);
        if ((uint32_t)(now - t0) > s_dbg_send_max_us) s_dbg_send_max_us = (uint32_t)(now - t0);
        if ((now - s_dbg_last_us >= 1000000 && s_dbg_send_max_us >= 300 * 1000) || sent <= 0) {
            s_dbg_last_us = now;
            tcp_dbg(sent <= 0 ? "GUI LOI" : "dang gui");
        }
    }
    if (sent <= 0) {
        return -1;
    }

    s_tx_seq++;
    s_tx_samples += samples;
    return (int)len;   /* tra ve so byte PCM, khong tinh header */
}

esp_err_t voice_backend_end_turn(voice_end_reason_t reason)
{
    if (s_state == ST_CANCELLING || s_state == ST_IDLE) {
        return ESP_OK;   /* phien da huy / da ket thuc: khong con input_end */
    }
    if (s_state == ST_STREAMING) {
        s_state = ST_WAIT_RESPONSE;
    }
    return send_input_end(reason);
}

esp_err_t voice_backend_cancel(const char *reason)
{
    /* Dung loa ngay ca khi khong co phien (vd dang phat cau dap / chime). */
    audio_output_abort();
    if (s_state == ST_IDLE || s_state == ST_CANCELLING) {
        return ESP_OK;
    }
    s_state = ST_CANCELLING;
    /* Ai dang cho session_ready (mic_send_task) thoat ngay. */
    xEventGroupSetBits(s_ready_eg, FAIL_BIT);
    esp_err_t err = send_cancel(reason);
    if (err != ESP_OK) {
        /* Khong gui duoc (mat mang): khong co session_end nao de cho. */
        finish_turn();
    }
    return err;
}

bool voice_backend_is_busy(void)
{
    return s_state != ST_IDLE;
}

esp_err_t voice_backend_wait_idle(uint32_t timeout_ms)
{
    if (s_state == ST_IDLE) {
        return ESP_OK;
    }
    const EventBits_t b = xEventGroupWaitBits(s_ready_eg, IDLE_BIT, pdFALSE, pdFALSE,
                                              pdMS_TO_TICKS(timeout_ms));
    if (b & IDLE_BIT) {
        return ESP_OK;
    }
    ESP_LOGW(TAG, "Qua %u ms chua co session_end cho phien cu - coi nhu da ket thuc",
             (unsigned)timeout_ms);
    finish_turn();
    return ESP_ERR_TIMEOUT;
}

bool voice_backend_suppress_wake(void)
{
    /* Chu "Vika" la TU DAU TIEN cua cau bao cho ("Vika dang tim kiem..."): chi
     * chan 1,2 s dau cua cau bao (theo so mau DA PHAT, khong theo dong ho - server
     * co the day audio cham hon thoi gian thuc). Phan con lai do cong nang luong
     * mic/loa trong kws_task bao ve. */
    if (s_state != ST_PLAYING || s_notice_samples == 0) {
        return false;
    }
    const uint32_t guard = (s_notice_samples < 19200u) ? s_notice_samples : 19200u;
    audio_output_stats_t st;
    audio_output_get_stats(&st);
    const uint32_t played = st.total_bytes / 2u;
    if (played < guard) {
        ESP_LOGI(TAG, "Wake trong doan dau cau bao cho (da phat %u/%u mau)",
                 (unsigned)played, (unsigned)guard);
        return true;
    }
    return false;
}

const char *voice_backend_name(void)
{
    return "ServerVika gateway";
}
