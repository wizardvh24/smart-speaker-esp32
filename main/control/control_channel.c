/*
 * Kenh /v1/control - xem control_channel.h va document/dieukhienthietbi.html.
 *
 * Kien truc giong vika_backend.c: event handler cua WebSocket va callback cua
 * MQTT chi chep ban tin roi day vao queue; moi logic va moi lan gui nam trong
 * control_task. Nho vay device_catalogue khong can mutex.
 */

#include "control_channel.h"
#include "control_proto.h"
#include "device_catalogue.h"
#include "gw_bridge.h"
#include "vika_protocol.h"
#include "vika_credentials.h"
#include "voice_session.h"
#include "audio_output.h"
#if CONFIG_SCHEDULE_ENABLE
#include "scheduler.h"
/* Lap lich chay trong control_task (HTTP tai cau nhac, NVS, giai ma ADPCM). */
#define CTL_TASK_STACK 6144
#else
#define CTL_TASK_STACK 4096
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_websocket_client.h"
#include "sdkconfig.h"

#ifndef VIKA_CONTROL_URI
#define VIKA_CONTROL_URI ""
#endif

static const char *TAG = "vika_ctl";

#define WS_BUFFER_BYTES      1024   /* thu vien tu chia/ghep frame; ban tin lon van gui/nhan duoc */
#define DEDUP_SLOTS          8
#define BACKOFF_MIN_MS       2000
#define BACKOFF_MAX_MS       (5 * 60 * 1000)

typedef enum {
    Q_WS_CONNECTED = 0,
    Q_WS_DISCONNECTED,
    Q_WS_TEXT,
    Q_GW_TABLE,
    Q_GW_EVENT,
    Q_GW_LIST_PUSH,
} q_kind_t;

typedef struct {
    q_kind_t kind;
    char    *buf;     /* PSRAM, nguoi nhan free() */
    size_t   len;
} q_item_t;

typedef struct {
    char      command_id[CTL_UUID_LEN];
    uint32_t  content_hash;
    char     *result_json;   /* command_result da gui */
} dedup_t;

static esp_websocket_client_handle_t s_ws;
static QueueHandle_t s_q;
static char          s_uri[128];
static char          s_boot_id[CTL_UUID_LEN];
static char          s_conn_id[CTL_UUID_LEN];
static volatile bool s_ws_connected;
static bool          s_ready;               /* da nhan hub_ready */
static uint32_t      s_hb_ms = 15000;
static uint32_t      s_cmd_timeout_ms = 5000;
static int64_t       s_last_hb_us;
static int64_t       s_hello_sent_us;
static bool          s_refresh_pending;
static char         *s_rx;                  /* ghep message WS, cap phat theo tung message */
static size_t        s_rx_len;
static size_t        s_rx_cap;
static int           s_last_http = -1;
static int           s_backoff_ms = BACKOFF_MIN_MS;
static volatile int64_t s_ws_closed_us;     /* != 0: server da dong, cho mo lai */
static dedup_t       s_dedup[DEDUP_SLOTS];
static int           s_dedup_next;

/* ============================================================ gui */

static int send_text(const char *txt, size_t n)
{
    if (!s_ws_connected) {
        return -1;
    }
    const int sent = esp_websocket_client_send_text(s_ws, txt, (int)n, pdMS_TO_TICKS(3000));
    if (sent < 0) {
        ESP_LOGW(TAG, "Gui that bai (%u byte)", (unsigned)n);
    }
    return sent;
}

/* Ban tin nho (ack, result, heartbeat...): in cJSON dung kich thuoc roi giai phong. */
static int send_json(cJSON *msg)
{
    char *txt = cJSON_PrintUnformatted(msg);
    cJSON_Delete(msg);
    if (txt == NULL) {
        ESP_LOGE(TAG, "Khong du bo nho in ban tin");
        return -1;
    }
    const int sent = send_text(txt, strlen(txt));
    free(txt);
    return sent;
}

/*
 * hub_hello / catalogue: ghi thang ra chuoi (khong dung cay cJSON), dem kich
 * thuoc o luot 1 roi cap phat dung bang do o luot 2.
 */
static void write_catalogue_msg(jw_t *w, const char *type, const char *request_id, int *ndev)
{
    jw_raw(w, "{\"v\":1,");
    jw_kv_str(w, "type", type, true);
    if (strcmp(type, "hub_hello") == 0) {
        jw_kv_str(w, "hub_id", VIKA_DEVICE_ID, true);
    } else {
        jw_kv_str(w, "connection_id", s_conn_id, true);
    }
    jw_kv_str(w, "boot_id", s_boot_id, true);
    if (request_id && request_id[0]) {
        jw_kv_str(w, "request_id", request_id, true);
    }
    jw_kv_int(w, "catalogue_version", (long)catalogue_version(), true);
#if CONFIG_SCHEDULE_ENABLE
    if (strcmp(type, "hub_hello") == 0) {
        /* Khai bao profile lap lich (huong dan lap lich server muc 2.1) */
        scheduler_write_hello(w);
    }
#endif
    jw_raw(w, "\"complete\":true,");
    *ndev = catalogue_write_devices(w, CTL_MAX_MESSAGE_BYTES - 2);
    jw_raw(w, "}");
}

static bool send_catalogue_msg(const char *type, const char *request_id)
{
    jw_t w = { 0 };
    int ndev = 0;
    write_catalogue_msg(&w, type, request_id, &ndev);   /* luot 1: dem */

    const size_t need = w.len + 1;
    if (!ctl_mem_ok(need)) {
        ESP_LOGE(TAG, "Khong du SRAM dung %s (%u byte) - bo qua de giu cho kenh thoai",
                 type, (unsigned)need);
        return false;
    }
    w.buf = ctl_alloc(need);
    if (w.buf == NULL) {
        return false;
    }
    w.cap = need;
    w.len = 0;
    write_catalogue_msg(&w, type, request_id, &ndev);   /* luot 2: ghi */

    ESP_LOGI(TAG, "-> %s v%lu (%d dich, %u byte)%s", type, (unsigned long)catalogue_version(),
             ndev, (unsigned)w.len, request_id ? " tra loi catalogue_request" : "");
    send_text(w.buf, w.len);
    free(w.buf);
    return true;
}

static void send_hub_hello(void)
{
    send_catalogue_msg("hub_hello", NULL);
    s_hello_sent_us = esp_timer_get_time();
}

static void send_catalogue(const char *request_id)
{
    send_catalogue_msg("catalogue", request_id);
}

static void send_catalogue_error(const char *request_id, const char *error)
{
    cJSON *msg = ctl_msg_new("catalogue_error");
    ctl_msg_add_ids(msg, s_conn_id, s_boot_id);
    cJSON_AddStringToObject(msg, "request_id", request_id);
    cJSON_AddStringToObject(msg, "error", error);
    ESP_LOGW(TAG, "-> catalogue_error %s", error);
    send_json(msg);
}

/* Mau heartbeat chua co trong tai lieu - dung cung khung voi cac ban tin khac. */
static void send_heartbeat(void)
{
    cJSON *msg = ctl_msg_new("heartbeat");
    ctl_msg_add_ids(msg, s_conn_id, s_boot_id);
    cJSON_AddStringToObject(msg, "hub_id", VIKA_DEVICE_ID);
    cJSON_AddNumberToObject(msg, "catalogue_version", catalogue_version());
    send_json(msg);
}

/* ============================================================ danh muc */

/*
 * Hoi listDevice LAN LUOT TUNG gateway trong bang (moi con nhu nhau) trong
 * tong thoi gian budget_ms. Con nao khong tra loi / het gio thi giu nguyen
 * thiet bi cu cua no; con da mat khoi bang thi thiet bi cua no bi xoa.
 */
static void refresh_catalogue(const char *request_id, uint32_t budget_ms)
{
    s_refresh_pending = false;

    gw_info_t gws[GW_MAX_GATEWAYS];
    const int n = gw_discovery_list(gws, GW_MAX_GATEWAYS);
    if (n == 0) {
        /* Chua nghe thay gateway nao (vd vua boot): giu danh muc cache, khong xoa. */
        if (request_id && s_ready) {
            send_catalogue_error(request_id, "discovery_failed");
        }
        return;
    }

    const int64_t deadline = esp_timer_get_time() + (int64_t)budget_ms * 1000;
    int answered = 0;
    catalogue_build_begin();
    for (int i = 0; i < n; i++) {
        const int64_t left_ms = (deadline - esp_timer_get_time()) / 1000;
        esp_err_t err = ESP_ERR_TIMEOUT;
        if (left_ms > 300) {
            uint32_t t = (uint32_t)left_ms;
            if (t > CONFIG_DEVICE_CONTROL_LIST_TIMEOUT_MS) {
                t = CONFIG_DEVICE_CONTROL_LIST_TIMEOUT_MS;
            }
            char *buf = NULL;
            size_t len = 0;
            err = gw_bridge_fetch_devices(&gws[i], &buf, &len, t);
            if (err == ESP_OK) {
                err = catalogue_build_add(buf, len, gws[i].mac);
                free(buf);
            }
        }
        if (err == ESP_OK) {
            answered++;
        } else {
            catalogue_build_keep(gws[i].mac);
            ESP_LOGW(TAG, "Gateway %s khong cap nhat duoc - giu %d dich cu", gws[i].mac,
                     catalogue_count_for(gws[i].mac));
        }
    }
    bool changed = false;
    catalogue_build_commit(&changed);
    ESP_LOGI(TAG, "Danh muc: %d/%d gateway tra loi, %d dich", answered, n, catalogue_count());

    gw_bridge_keep_alive_connection();   /* quay ve mot ket noi thuong truc */

    if (!s_ready) {
        return;   /* chua co connection_id; hub_hello sau se mang ban moi */
    }
    if (request_id) {
        if (answered > 0) {
            send_catalogue(request_id);
        } else {
            send_catalogue_error(request_id, "discovery_failed");
        }
    } else if (changed) {
        send_catalogue(NULL);
    }
}

/* ============================================================ lenh */

/* Kiem tra value theo trait. Tra state (cJSON moi) va value dang chuoi cho gateway. */
static bool validate_value(const char *trait, uint8_t traits, const cJSON *val,
                           char *wire, size_t wire_cap, cJSON **state_val)
{
    long n;
    if (strcmp(trait, "traitOnOff") == 0) {
        if (!(traits & CAT_TRAIT_ONOFF) || !cJSON_IsString(val) ||
            (strcmp(val->valuestring, "On") != 0 && strcmp(val->valuestring, "Off") != 0)) {
            return false;
        }
        strlcpy(wire, val->valuestring, wire_cap);
        *state_val = cJSON_CreateString(val->valuestring);
        return true;
    }

    if (strcmp(trait, "traitColor") == 0) {
        if (!(traits & CAT_TRAIT_COLOR)) {
            return false;
        }
        int rgb[3];
        if (cJSON_IsArray(val) && cJSON_GetArraySize(val) == 3) {
            for (int i = 0; i < 3; i++) {
                const cJSON *c = cJSON_GetArrayItem(val, i);
                if (!cJSON_IsNumber(c)) return false;
                rgb[i] = (int)c->valuedouble;
            }
        } else if (!cJSON_IsString(val) ||
                   sscanf(val->valuestring, "%d,%d,%d", &rgb[0], &rgb[1], &rgb[2]) != 3) {
            return false;
        }
        for (int i = 0; i < 3; i++) {
            if (rgb[i] < 0 || rgb[i] > 255) return false;
        }
        snprintf(wire, wire_cap, "%d,%d,%d", rgb[0], rgb[1], rgb[2]);
        *state_val = cJSON_CreateIntArray(rgb, 3);
        return true;
    }

    long lo, hi;
    if (strcmp(trait, "traitBrightness") == 0 && (traits & CAT_TRAIT_BRIGHTNESS)) {
        lo = 0; hi = 100;
    } else if (strcmp(trait, "traitTempColor") == 0 && (traits & CAT_TRAIT_TEMPCOLOR)) {
        lo = CAT_TEMPCOLOR_MIN; hi = CAT_TEMPCOLOR_MAX;
    } else {
        return false;
    }
    if (cJSON_IsNumber(val)) {
        n = (long)val->valuedouble;
    } else if (cJSON_IsString(val)) {
        char *end = NULL;
        n = strtol(val->valuestring, &end, 10);
        if (end == val->valuestring || *end != 0) return false;
    } else {
        return false;
    }
    if (n < lo || n > hi) {
        return false;
    }
    snprintf(wire, wire_cap, "%ld", n);
    *state_val = cJSON_CreateNumber((double)n);
    return true;
}

static uint32_t content_hash(const cJSON *cmd)
{
    char *dm = cJSON_PrintUnformatted(cJSON_GetObjectItemCaseSensitive(cmd, "dataMessage"));
    uint32_t h = 2166136261u;
    const char *parts[2] = { ctl_json_str(cmd, "device_id"), dm ? dm : "" };
    for (int k = 0; k < 2; k++) {
        for (const char *p = parts[k]; *p; p++) {
            h = (h ^ (uint8_t)*p) * 16777619u;
        }
    }
    free(dm);
    return h;
}

static void send_result(const char *command_id, const char *device_id, const char *status,
                        const char *error, cJSON *state, uint32_t revision,
                        const char *state_source, uint32_t hash)
{
    cJSON *msg = ctl_msg_new("command_result");
    cJSON_AddStringToObject(msg, "command_id", command_id);
    ctl_msg_add_ids(msg, s_conn_id, s_boot_id);
    cJSON_AddStringToObject(msg, "device_id", device_id);
    cJSON_AddStringToObject(msg, "status", status);
    if (error) {
        cJSON_AddStringToObject(msg, "error", error);
    }
    if (state) {
        cJSON_AddItemToObject(msg, "state", state);
        cJSON_AddNumberToObject(msg, "revision", revision);
        cJSON_AddStringToObject(msg, "state_source", state_source);
    }

    /* Nho ket qua de lenh lap lai cung command_id nhan dung ket qua cu. */
    dedup_t *d = &s_dedup[s_dedup_next];
    s_dedup_next = (s_dedup_next + 1) % DEDUP_SLOTS;
    free(d->result_json);
    strlcpy(d->command_id, command_id, sizeof(d->command_id));
    d->content_hash = hash;
    d->result_json = cJSON_PrintUnformatted(msg);

    ESP_LOGI(TAG, "-> command_result %s %s%s%s", device_id, status,
             error ? " error=" : "", error ? error : "");
    send_json(msg);
}

static void send_ack(const char *command_id, const char *device_id)
{
    cJSON *msg = ctl_msg_new("command_ack");
    cJSON_AddStringToObject(msg, "command_id", command_id);
    ctl_msg_add_ids(msg, s_conn_id, s_boot_id);
    cJSON_AddStringToObject(msg, "device_id", device_id);
    cJSON_AddStringToObject(msg, "status", "accepted");
    send_json(msg);
}

/* ============================================================ cho lap lich */

bool control_channel_ready(void)
{
    return s_ready && s_ws_connected;
}

int control_channel_send(cJSON *msg)
{
    if (!control_channel_ready()) {
        cJSON_Delete(msg);
        return -1;
    }
    ctl_msg_add_ids(msg, s_conn_id, s_boot_id);
    return send_json(msg);
}

const char *control_exec_scheduled_command(const cJSON *action, char *err, size_t err_cap)
{
    err[0] = 0;
    const char *device_id = ctl_json_str(action, "device_id");
    const cJSON *dm = cJSON_GetObjectItemCaseSensitive(action, "dataMessage");
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(
        cJSON_GetObjectItemCaseSensitive(dm, "properties"), "data");
    const char *trait = ctl_json_str(data, "traitName");

    /* Cung kiem tra nhu lenh tuc thoi: dich con trong danh muc, dung dia chi, gia tri hop le */
    const cat_entry_t *e = catalogue_find(device_id);
    if (e == NULL ||
        strcmp(ctl_json_str(data, "deviceID"), e->device_id) != 0 ||
        strcasecmp(ctl_json_str(data, "deviceEUI"), e->eui) != 0 ||
        !catalogue_child_matches(e, cJSON_GetObjectItemCaseSensitive(data, "child"))) {
        strlcpy(err, "device_denied", err_cap);
        return "failed";
    }
    char wire[20];
    cJSON *state_val = NULL;
    if (!validate_value(trait, e->traits, cJSON_GetObjectItemCaseSensitive(data, "value"),
                        wire, sizeof(wire), &state_val)) {
        strlcpy(err, "invalid_value", err_cap);
        return "failed";
    }
    cJSON_Delete(state_val);

    /* Dung khung lenh VIKA de dung lai gw_bridge_execute(): requestID moi moi lan chay */
    char rid[CTL_UUID_LEN];
    vika_uuid4(rid);
    cJSON *cmd = cJSON_CreateObject();
    cJSON_AddStringToObject(cmd, "command_id", rid);
    cJSON_AddStringToObject(cmd, "requestID", rid);
    cJSON_AddStringToObject(cmd, "typeMessage", "control");
    cJSON_AddItemToObject(cmd, "dataMessage", cJSON_Duplicate(dm, true));

    ESP_LOGI(TAG, "Lich: dieu khien %s %s=%s", device_id, trait, wire);
    /* Hop dong lap lich: timeout 5 s moi command, het gio = unknown (khong tu retry) */
    uint32_t tmo = CONFIG_DEVICE_CONTROL_CMD_TIMEOUT_MS;
    if (tmo > 5000) tmo = 5000;
    char gerr[48] = "";
    const gw_exec_status_t st = gw_bridge_execute(cmd, e, trait, wire, tmo, gerr, sizeof(gerr));
    cJSON_Delete(cmd);
    switch (st) {
    case GW_EXEC_CONFIRMED:
    case GW_EXEC_DELIVERED:
        return "succeeded";
    case GW_EXEC_NO_CONFIRM:
        strlcpy(err, "timeout", err_cap);
        return "unknown";   /* da gui nhung khong ro hieu ung */
    default:
        strlcpy(err, gerr[0] ? gerr : "hardware_error", err_cap);
        return "failed";
    }
}

static void handle_command(const cJSON *cmd)
{
    const char *command_id = ctl_json_str(cmd, "command_id");
    const char *device_id  = ctl_json_str(cmd, "device_id");
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(
        cJSON_GetObjectItemCaseSensitive(
            cJSON_GetObjectItemCaseSensitive(cmd, "dataMessage"), "properties"), "data");
    const char *trait = ctl_json_str(data, "traitName");
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(data, "value");

    ESP_LOGI(TAG, "<- command %s: %s %s", command_id, device_id, trait);
    if (command_id[0] == 0) {
        ESP_LOGE(TAG, "command thieu command_id - bo qua");
        return;
    }

    /* 1. Chong lap */
    const uint32_t hash = content_hash(cmd);
    for (int i = 0; i < DEDUP_SLOTS; i++) {
        dedup_t *d = &s_dedup[i];
        if (d->command_id[0] && strcmp(d->command_id, command_id) == 0) {
            if (d->content_hash == hash && d->result_json) {
                ESP_LOGW(TAG, "command_id lap lai - gui lai ket qua cu, KHONG thuc thi lan hai");
                if (s_ws_connected) {
                    esp_websocket_client_send_text(s_ws, d->result_json, strlen(d->result_json),
                                                   pdMS_TO_TICKS(3000));
                }
            } else {
                send_result(command_id, device_id, "failed", "duplicate_command_id", NULL, 0, NULL, hash);
            }
            return;
        }
    }

    /* 2. Dung ket noi / boot nay */
    if (strcmp(ctl_json_str(cmd, "connection_id"), s_conn_id) != 0 ||
        strcmp(ctl_json_str(cmd, "boot_id"), s_boot_id) != 0) {
        send_result(command_id, device_id, "failed", "stale_connection", NULL, 0, NULL, hash);
        return;
    }

    /* 3. Han lenh */
    const int64_t expires = ctl_parse_iso8601_ms(ctl_json_str(cmd, "expires_at"));
    const int64_t now = ctl_time_now_ms();
    if (expires > 0 && now > 0 && now >= expires) {
        send_result(command_id, device_id, "failed", "expired", NULL, 0, NULL, hash);
        return;
    }

    /* 4. Dich, dia chi phan cung, trait, gia tri */
    const cat_entry_t *e = catalogue_find(device_id);
    if (e == NULL ||
        strcmp(ctl_json_str(data, "deviceID"), e->device_id) != 0 ||
        strcasecmp(ctl_json_str(data, "deviceEUI"), e->eui) != 0 ||
        !catalogue_child_matches(e, cJSON_GetObjectItemCaseSensitive(data, "child"))) {
        ESP_LOGW(TAG, "Dich %s khong khop danh muc (deviceID/EUI/child)", device_id);
        send_result(command_id, device_id, "failed", "device_denied", NULL, 0, NULL, hash);
        return;
    }
    char wire[20];
    cJSON *state_val = NULL;
    if (!validate_value(trait, e->traits, value, wire, sizeof(wire), &state_val)) {
        send_result(command_id, device_id, "failed", "invalid_value", NULL, 0, NULL, hash);
        return;
    }

    /* 5. Nhan lenh, roi thuc thi */
    send_ack(command_id, device_id);

    uint32_t timeout = CONFIG_DEVICE_CONTROL_CMD_TIMEOUT_MS;
    if (timeout > s_cmd_timeout_ms) {
        timeout = s_cmd_timeout_ms;
    }
    if (expires > 0 && now > 0) {
        const int64_t left = expires - ctl_time_now_ms() - 300;   /* chua cho gui result */
        if (left <= 0) {
            cJSON_Delete(state_val);
            send_result(command_id, device_id, "failed", "expired", NULL, 0, NULL, hash);
            return;
        }
        if (left < timeout) {
            timeout = (uint32_t)left;
        }
    }

    char err[48];
    const gw_exec_status_t st = gw_bridge_execute(cmd, e, trait, wire, timeout, err, sizeof(err));

    cJSON *state = NULL;
    switch (st) {
    case GW_EXEC_CONFIRMED:
    case GW_EXEC_DELIVERED:
        state = cJSON_CreateObject();
        cJSON_AddItemToObject(state, trait, state_val);
        send_result(command_id, device_id, "succeeded", NULL, state, catalogue_bump_revision(e),
                    st == GW_EXEC_CONFIRMED ? gw_bridge_last_state_source() : "unknown", hash);
        if (st == GW_EXEC_DELIVERED) {
            ESP_LOGW(TAG, "Che do PUBACK: chi biet broker da nhan, chua chac thiet bi da chay");
        }
        break;
    case GW_EXEC_NO_CONFIRM:
        /* Khong gui result: VIKA se noi "da gui nhung chua nhan xac nhan"
         * thay vi noi sai "da bat" (dieukhienthietbi.html muc 6). */
        cJSON_Delete(state_val);
        ESP_LOGW(TAG, "Khong co xac nhan tu gateway - khong gui command_result");
        break;
    default:
        cJSON_Delete(state_val);
        send_result(command_id, device_id, "failed", err[0] ? err : "hardware_error",
                    NULL, 0, NULL, hash);
        break;
    }
}

/* ============================================================ su kien gateway */

static cJSON *state_from_update(const char *trait, const cJSON *v)
{
    if (strcmp(trait, "traitOnOff") == 0) {
        if (cJSON_IsNumber(v)) {
            return cJSON_CreateString(v->valuedouble != 0 ? "On" : "Off");
        }
        if (cJSON_IsString(v)) {
            const bool on = strcasecmp(v->valuestring, "On") == 0 || strcmp(v->valuestring, "1") == 0;
            return cJSON_CreateString(on ? "On" : "Off");
        }
        return NULL;
    }
    if (strcmp(trait, "traitColor") == 0) {
        int rgb[3];
        if (cJSON_IsString(v) && sscanf(v->valuestring, "%d,%d,%d", &rgb[0], &rgb[1], &rgb[2]) == 3) {
            return cJSON_CreateIntArray(rgb, 3);
        }
        return cJSON_IsArray(v) ? cJSON_Duplicate(v, true) : NULL;
    }
    if (strcmp(trait, "traitBrightness") == 0 || strcmp(trait, "traitTempColor") == 0) {
        if (cJSON_IsNumber(v)) return cJSON_CreateNumber(v->valuedouble);
        if (cJSON_IsString(v)) return cJSON_CreateNumber(strtol(v->valuestring, NULL, 10));
    }
    return NULL;
}

static void handle_gw_event(const char *buf, size_t len)
{
    cJSON *j = cJSON_ParseWithLength(buf, len);
    if (j == NULL) {
        return;
    }
    /* Khung chuan (speaker_communication.md muc 2.4) la PHANG:
     *   {"eventType":"updateTrait","deviceEUI","child","trait","value","timeStamp"}
     * Van nhan khung long dataMessage.properties.{command,data} (muc 3.4 tai
     * lieu gateway) phong khi gateway gui dang do. */
    const char *command;
    const cJSON *data;
    if (cJSON_HasObjectItem(j, "eventType")) {
        command = ctl_json_str(j, "eventType");
        data = j;
    } else {
        const cJSON *props = cJSON_GetObjectItemCaseSensitive(
            cJSON_GetObjectItemCaseSensitive(j, "dataMessage"), "properties");
        command = ctl_json_str(props, "command");
        data = cJSON_GetObjectItemCaseSensitive(props, "data");
    }

    if (strcmp(command, "updateTrait") == 0) {
        const cat_entry_t *e = catalogue_find_hw(ctl_json_str(data, "deviceEUI"),
                                                 cJSON_GetObjectItemCaseSensitive(data, "child"));
        const char *trait = ctl_json_str(data, "trait");
        if (trait[0] == 0) {
            trait = ctl_json_str(data, "traitName");
        }
        cJSON *v = e ? state_from_update(trait, cJSON_GetObjectItemCaseSensitive(data, "value")) : NULL;
        if (v && s_ready) {
            cJSON *msg = ctl_msg_new("state_report");
            ctl_msg_add_ids(msg, s_conn_id, s_boot_id);
            cJSON_AddStringToObject(msg, "device_id", e->id);
            cJSON *state = cJSON_AddObjectToObject(msg, "state");
            cJSON_AddItemToObject(state, trait, v);
            cJSON_AddNumberToObject(msg, "revision", catalogue_bump_revision(e));
            cJSON_AddStringToObject(msg, "state_source", "device");
            ESP_LOGI(TAG, "-> state_report %s %s", e->id, trait);
            send_json(msg);
        } else {
            cJSON_Delete(v);
        }
    } else if (strcmp(command, "addDevice") == 0 || strcmp(command, "deleteDevice") == 0 ||
               strcmp(command, "removeDevice") == 0) {
        ESP_LOGI(TAG, "Gateway bao %s - hoi lai danh sach", command);
        s_refresh_pending = true;
    }
    cJSON_Delete(j);
}

/* ============================================================ tu VIKA */

static void handle_server_text(const char *buf, size_t len)
{
    cJSON *j = cJSON_ParseWithLength(buf, len);
    if (j == NULL) {
        ESP_LOGW(TAG, "Ban tin khong phai JSON (%u byte)", (unsigned)len);
        return;
    }
    const char *type = ctl_json_str(j, "type");

    if (strcmp(type, "hub_ready") == 0) {
        strlcpy(s_conn_id, ctl_json_str(j, "connection_id"), sizeof(s_conn_id));
        const cJSON *hb = cJSON_GetObjectItemCaseSensitive(j, "heartbeat_seconds");
        const cJSON *ct = cJSON_GetObjectItemCaseSensitive(j, "command_timeout_seconds");
        s_hb_ms = (cJSON_IsNumber(hb) && hb->valuedouble >= 1) ? (uint32_t)(hb->valuedouble * 1000) : 15000;
        s_cmd_timeout_ms = (cJSON_IsNumber(ct) && ct->valuedouble >= 1) ? (uint32_t)(ct->valuedouble * 1000) : 5000;
        ctl_time_sync(ctl_parse_iso8601_ms(ctl_json_str(j, "server_time")));
        s_ready = true;
        s_backoff_ms = BACKOFF_MIN_MS;   /* phien hop le: lan sau mat ket noi thu lai nhanh */
        esp_websocket_client_set_reconnect_timeout(s_ws, s_backoff_ms);
        s_last_hb_us = esp_timer_get_time();
        ESP_LOGI(TAG, "<- hub_ready connection_id=%s heartbeat=%lus (dong ho %s)", s_conn_id,
                 (unsigned long)(s_hb_ms / 1000), ctl_time_now_ms() > 0 ? "da dong bo" : "CHUA dong bo");
        s_refresh_pending = true;   /* lay danh muc moi nhat tu gateway */
#if CONFIG_SCHEDULE_ENABLE
        scheduler_on_ready(j);
#endif
#if CONFIG_SCHEDULE_ENABLE
    } else if (scheduler_owns(type)) {
        if (s_ready) {
            ESP_LOGI(TAG, "<- %s", type);
            scheduler_handle_message(j, type);
        }
#endif
    } else if (strcmp(type, "command") == 0) {
        if (!s_ready) {
            ESP_LOGW(TAG, "command truoc hub_ready - bo qua");
        } else {
            handle_command(j);
        }
    } else if (strcmp(type, "catalogue_request") == 0) {
        const char *rid = ctl_json_str(j, "request_id");
        ESP_LOGI(TAG, "<- catalogue_request (%s)", ctl_json_str(j, "reason"));
        uint32_t timeout = CONFIG_DEVICE_CONTROL_LIST_TIMEOUT_MS;
        const int64_t exp = ctl_parse_iso8601_ms(ctl_json_str(j, "expires_at"));
        const int64_t now = ctl_time_now_ms();
        if (exp > 0 && now > 0) {
            const int64_t left = exp - now - 500;
            timeout = (left <= 0) ? 0 : (left < timeout ? (uint32_t)left : timeout);
        }
        char rid_copy[CTL_UUID_LEN];
        strlcpy(rid_copy, rid, sizeof(rid_copy));
        if (timeout == 0) {
            send_catalogue_error(rid_copy, "expired");
        } else {
            refresh_catalogue(rid_copy, timeout);
        }
    } else if (strcmp(type, "catalogue_ack") == 0) {
        const cJSON *acc = cJSON_GetObjectItemCaseSensitive(j, "accepted");
        if (cJSON_IsFalse(acc)) {
            ESP_LOGW(TAG, "<- catalogue_ack TU CHOI: %s", ctl_json_str(j, "reason"));
        } else {
            ESP_LOGI(TAG, "<- catalogue_ack");
        }
    } else if (strcmp(type, "error") == 0) {
        ESP_LOGE(TAG, "<- error %s: %s", ctl_json_str(j, "code"), ctl_json_str(j, "message"));
    } else {
        ESP_LOGD(TAG, "<- %s (chua xu ly)", type);
    }
    cJSON_Delete(j);
}

/* ============================================================ WebSocket */

static void post(q_kind_t kind, char *buf, size_t len)
{
    q_item_t it = { .kind = kind, .buf = buf, .len = len };
    if (xQueueSend(s_q, &it, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Queue day - bo su kien %d", kind);
        free(buf);
    }
}

static void ws_event_handler(void *arg, esp_event_base_t base, int32_t id, void *event_data)
{
    (void)arg;
    (void)base;
    esp_websocket_event_data_t *d = (esp_websocket_event_data_t *)event_data;

    switch (id) {
    case WEBSOCKET_EVENT_CONNECTED:
        /* Khong reset backoff o day: server co the nhan TCP roi dong ngay
         * (vd control_connection_busy). Chi reset khi nhan hub_ready. */
        s_ws_connected = true;
        s_rx_len = 0;
        post(Q_WS_CONNECTED, NULL, 0);
        break;

    case WEBSOCKET_EVENT_CLOSED:
        /* Server dong chu dong (frame close): thu vien KHONG tu noi lai
         * (da thay tren board) -> control_task tu mo lai sau s_backoff_ms. */
        s_ws_closed_us = esp_timer_get_time();
        __attribute__((fallthrough));
    case WEBSOCKET_EVENT_DISCONNECTED:
        if (s_ws_connected) {
            post(Q_WS_DISCONNECTED, NULL, 0);
        }
        s_ws_connected = false;
        s_rx_len = 0;
        break;

    case WEBSOCKET_EVENT_DATA:
        if (d->op_code == 0x08) {
            /* Frame close: 2 byte ma (big-endian) + ly do. Server dong vi sai
             * hub_hello / token / phien ban se noi ro o day. */
            if (d->data_len >= 2) {
                const uint8_t *b = (const uint8_t *)d->data_ptr;
                ESP_LOGW(TAG, "Server dong /v1/control: ma %u, ly do '%.*s'",
                         (unsigned)((b[0] << 8) | b[1]), d->data_len - 2, d->data_ptr + 2);
            } else {
                ESP_LOGW(TAG, "Server dong /v1/control (khong co ma)");
            }
            break;
        }
        if (d->op_code == 0x09 || d->op_code == 0x0A) {
            break;
        }
        if (d->payload_offset == 0) {
            /* Dau message: cap phat dung kich thuoc ca message (khong giu buffer 8 KB co dinh) */
            free(s_rx);
            s_rx = NULL;
            s_rx_len = 0;
            s_rx_cap = (d->payload_len > 0) ? (size_t)d->payload_len : (size_t)d->data_len;
            if (s_rx_cap == 0) {
                break;
            }
            if (s_rx_cap > CTL_MAX_MESSAGE_BYTES || !ctl_mem_ok(s_rx_cap + 1)) {
                ESP_LOGE(TAG, "Bo ban tin %u byte (vuot tran hoac thieu SRAM)", (unsigned)s_rx_cap);
                break;
            }
            s_rx = ctl_alloc(s_rx_cap + 1);
        }
        if (s_rx == NULL || s_rx_len + d->data_len > s_rx_cap) {
            break;
        }
        memcpy(s_rx + s_rx_len, d->data_ptr, d->data_len);
        s_rx_len += d->data_len;
        if (s_rx_len < s_rx_cap) {
            break;   /* con manh sau */
        }
        s_rx[s_rx_len] = 0;
        post(Q_WS_TEXT, s_rx, s_rx_len);   /* chuyen quyen so huu cho control_task */
        s_rx = NULL;
        s_rx_len = 0;
        break;

    case WEBSOCKET_EVENT_ERROR: {
        /* Thu vien giu ma HTTP cua lan handshake that bai truoc: chi tin no khi
         * loi xay ra luc dang ket noi (chua co ket noi). */
        const int http = (d && !s_ws_connected) ? d->error_handle.esp_ws_handshake_status_code : 0;
        /* Server chua deploy /v1/control: log mot lan, thu lai thua dan. */
        if (http != s_last_http) {
            if (http == 404) {
                ESP_LOGW(TAG, "Server chua co /v1/control (404) - thu lai dinh ky, kenh thoai khong anh huong");
            } else if (http == 401) {
                ESP_LOGE(TAG, "/v1/control tu choi token (401)");
            } else if (http == 503) {
                ESP_LOGW(TAG, "/v1/control 503 - server chua san sang hoac hub da co ket noi khac");
            } else if (http != 0) {
                ESP_LOGW(TAG, "/v1/control handshake HTTP %d", http);
            } else {
                ESP_LOGW(TAG, "/v1/control: loi mang - thu lai");
            }
            s_last_http = http;
        }
        s_backoff_ms = (s_backoff_ms * 2 > BACKOFF_MAX_MS) ? BACKOFF_MAX_MS : s_backoff_ms * 2;
        esp_websocket_client_set_reconnect_timeout(s_ws, s_backoff_ms);
        break;
    }
    default:
        break;
    }
}

/* ============================================================ gateway cb */

static void on_gw_msg(gw_msg_kind_t kind, char *buf, size_t len)
{
    post(kind == GW_MSG_EVENT ? Q_GW_EVENT : Q_GW_LIST_PUSH, buf, len);
}

/* Bang gateway doi (them / mat / doi IP) - goi tu task UDP. */
static void on_gw_table_changed(void)
{
    post(Q_GW_TABLE, NULL, 0);
}

/* ============================================================ task */

static void control_task(void *arg)
{
    (void)arg;
    for (;;) {
        q_item_t it;
        if (xQueueReceive(s_q, &it, pdMS_TO_TICKS(1000)) == pdTRUE) {
            switch (it.kind) {
            case Q_WS_CONNECTED:
                ESP_LOGI(TAG, "Da noi %s", s_uri);
                s_last_http = -1;
                s_ready = false;
                s_conn_id[0] = 0;
                send_hub_hello();   /* phai trong 5 s sau khi noi */
                break;
            case Q_WS_DISCONNECTED:
                ESP_LOGW(TAG, "Mat ket noi /v1/control");
                s_ready = false;
                s_conn_id[0] = 0;
                break;
            case Q_WS_TEXT:
                handle_server_text(it.buf, it.len);
                break;
            case Q_GW_TABLE:
                /* Them / mat gateway: hoi lai danh sach (khi ranh) va giu ket noi su kien */
                s_refresh_pending = true;
                gw_bridge_keep_alive_connection();
                break;
            case Q_GW_EVENT:
                handle_gw_event(it.buf, it.len);
                break;
            case Q_GW_LIST_PUSH:
                /* Gateway tu day danh sach: khong biet chac cua con nao -> hoi lai tat ca */
                s_refresh_pending = true;
                break;
            }
            free(it.buf);
        }

        const int64_t now = esp_timer_get_time();

#if CONFIG_SCHEDULE_ENABLE
        scheduler_tick();
#endif

        /* Theo doi SRAM: "min" la muc thap nhat tung cham tu luc boot - so quan
         * trong nhat de biet con du phong cho WiFi / luot thoai hay khong. */
        static int64_t s_last_mem_us;
        if (now - s_last_mem_us >= 60LL * 1000 * 1000) {
            s_last_mem_us = now;
            ESP_LOGI(TAG, "SRAM: free %u KB, min %u KB, largest %u KB",
                     (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                     (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024),
                     (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
        }

        /* Mo lai sau khi server dong chu dong, thua dan 2 s -> 5 phut. */
        if (s_ws_closed_us && !s_ws_connected &&
            now - s_ws_closed_us >= (int64_t)s_backoff_ms * 1000) {
            s_ws_closed_us = 0;
            ESP_LOGI(TAG, "Mo lai /v1/control (cho %d ms)", s_backoff_ms);
            s_backoff_ms = (s_backoff_ms * 2 > BACKOFF_MAX_MS) ? BACKOFF_MAX_MS : s_backoff_ms * 2;
            esp_websocket_client_stop(s_ws);
            esp_websocket_client_start(s_ws);
        }

        if (s_ready && now - s_last_hb_us >= (int64_t)s_hb_ms * 1000) {
            send_heartbeat();
            s_last_hb_us = now;
        }
        if (s_ws_connected && !s_ready && s_hello_sent_us &&
            now - s_hello_sent_us > 10LL * 1000 * 1000) {
            ESP_LOGW(TAG, "Chua nhan hub_ready sau 10 s - kiem tra hub_hello tren server");
            s_hello_sent_us = 0;
        }
        /* Viec tu phat (hoi lai danh muc ~ vai KB tam thoi, ghi flash tat cache
         * vai ms) chi lam khi KHONG dang thu/phat am thanh, de khong tranh SRAM
         * va CPU voi luot thoai. catalogue_request cua server van tra loi ngay. */
        const bool voice_busy = voice_session_is_streaming() || audio_output_is_active();
        if (!voice_busy && s_refresh_pending) {
            refresh_catalogue(NULL, CONFIG_DEVICE_CONTROL_LIST_TIMEOUT_MS * GW_MAX_GATEWAYS);
        }
        if (!voice_busy) {
            catalogue_flush_cache_if_dirty();
        }
    }
}

/* ============================================================ khoi dong */

static void build_uri(void)
{
    if (VIKA_CONTROL_URI[0]) {
        strlcpy(s_uri, VIKA_CONTROL_URI, sizeof(s_uri));
        return;
    }
    /* Suy tu kenh thoai: ws://host:8765/v1/voice -> ws://host:8765/v1/control */
    strlcpy(s_uri, VIKA_GATEWAY_URI, sizeof(s_uri));
    char *p = strstr(s_uri, "/v1/voice");
    if (p) {
        *p = 0;
    }
    strlcat(s_uri, "/v1/control", sizeof(s_uri));
}

esp_err_t control_channel_start(void)
{
    if (s_ws != NULL) {
        return ESP_OK;
    }
    /* Chot chan: khong du SRAM thi KHONG bat tinh nang, kenh thoai giu nguyen. */
    const size_t free_now = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    if (free_now < (size_t)CONFIG_DEVICE_CONTROL_MIN_FREE_KB * 1024) {
        ESP_LOGE(TAG, "SRAM trong %u KB < %d KB yeu cau - KHONG bat dieu khien thiet bi "
                      "(giam CONFIG_VIKA_V2_ARENA_KB hoac buffer thoai)",
                 (unsigned)(free_now / 1024), CONFIG_DEVICE_CONTROL_MIN_FREE_KB);
        return ESP_ERR_NO_MEM;
    }

    s_q = xQueueCreate(12, sizeof(q_item_t));
    if (s_q == NULL) {
        ESP_LOGE(TAG, "Khong du bo nho cho kenh dieu khien");
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = catalogue_init();
    if (err != ESP_OK) {
        return err;
    }
#if CONFIG_SCHEDULE_ENABLE
    if (scheduler_init() != ESP_OK) {
        ESP_LOGE(TAG, "Lap lich khong khoi dong duoc - cac chuc nang khac van chay");
    }
#endif
    vika_uuid4(s_boot_id);
    build_uri();

    /* Phai la static: thu vien giu con tro toi luc handshake. */
    static char auth_header[320];
    snprintf(auth_header, sizeof(auth_header), "Authorization: Bearer %s\r\n", VIKA_DEVICE_TOKEN);

    const esp_websocket_client_config_t cfg = {
        .uri                  = s_uri,
        .headers              = auth_header,
        .buffer_size          = WS_BUFFER_BYTES,
        .network_timeout_ms   = 10000,
        .reconnect_timeout_ms = BACKOFF_MIN_MS,
        .ping_interval_sec    = 20,
        .task_stack           = 3072,  /* handler chi cap phat + chep + day queue */
        .task_prio            = 3,     /* thap hon task thoai (5) */
    };
    s_ws = esp_websocket_client_init(&cfg);
    if (s_ws == NULL) {
        ESP_LOGE(TAG, "esp_websocket_client_init that bai");
        return ESP_FAIL;
    }
    esp_websocket_register_events(s_ws, WEBSOCKET_EVENT_ANY, ws_event_handler, NULL);

    if (xTaskCreate(control_task, "vika_ctl", CTL_TASK_STACK, NULL, 3, NULL) != pdPASS) {
        return ESP_FAIL;
    }

    err = gw_bridge_start(on_gw_msg, NULL, on_gw_table_changed);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Khong khoi dong duoc cau noi gateway: %s", esp_err_to_name(err));
        /* van mo kenh VIKA: danh muc cache/rong, lenh se bao gateway_unavailable */
    }

    ESP_LOGI(TAG, "Kenh dieu khien: hub_id=%s uri=%s", VIKA_DEVICE_ID, s_uri);
    return esp_websocket_client_start(s_ws);
}
