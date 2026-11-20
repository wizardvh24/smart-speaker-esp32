/*
 * Cau noi speaker -> CAC home gateway qua MQTT - xem gw_bridge.h.
 *
 * Moi gateway trong LAN duoc doi xu nhu nhau, nhung SRAM chi du cho MOT ket
 * noi MQTT (~8 KB/ket noi). Vi vay speaker luan phien: khi can noi chuyen voi
 * gateway X ma dang noi gateway khac, dong ket noi cu va noi sang X.
 *
 * Moi ham cong khai (tru gw_bridge_is_connected / speaker_mac) chi duoc goi tu
 * task control_channel - tung yeu cau mot - nen khong can khoa.
 */

#include "gw_bridge.h"
#include "gw_discovery.h"
#include "control_proto.h"
#include "vika_protocol.h"      /* vika_uuid4 */
#include "vika_credentials.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "mqtt_client.h"
#include "sdkconfig.h"

#ifndef GW_MQTT_USER
#error "Thieu GW_MQTT_USER/GW_MQTT_PASS trong main/network/vika_credentials.h - xem vika_credentials.h.example"
#endif

static const char *TAG = "gw_bridge";

/* Ban tin vao lon nhat (listDevice). Nam trong SRAM noi nen phai co tran. */
#define MAX_INBOUND_BYTES   (CONFIG_DEVICE_CONTROL_MAX_LIST_KB * 1024)
#define CONNECT_TIMEOUT_MS  2000

#define BIT_PUBACK      BIT0
#define BIT_RESULT      BIT1
#define BIT_LIST        BIT2
#define BIT_CONNECTED   BIT3

static esp_mqtt_client_handle_t s_client;
static EventGroupHandle_t       s_eg;
static volatile bool            s_connected;
static bool                     s_started;
static char                     s_cur_mac[13];      /* gateway dang noi ("" = chua) */
static char                     s_mac[13];          /* MAC speaker = sourceGateway */
static char                     s_client_id[32];
static char                     s_uri[48];
static char                     s_topic_mine[64];   /* multipleGateway/speaker/<MAC>/ */
static uint32_t                 s_bridge_seq;

static gw_msg_cb_t       s_msg_cb;
static gw_connected_cb_t s_conn_cb;

/* Ghep ban tin MQTT bi chia nhieu event */
static char   *s_rx;
static size_t  s_rx_total;
static size_t  s_rx_got;
static char    s_rx_topic[96];

/* Yeu cau dang cho (tung lenh mot) */
static volatile int s_puback_msg_id = -1;
static char         s_wait_req_id[CTL_UUID_LEN + 8];
static bool         s_result_ok;
static char         s_result_err[48];
static char         s_result_src[16] = "driver";
static char         s_list_req_id[CTL_UUID_LEN];
static char        *s_list_buf;
static size_t       s_list_len;

/* ------------------------------------------------------------ nhan */

/* Ma loi gateway (vd "DEVICE_NOT_FOUND") -> ma VIKA (chu thuong, vd "device_denied"). */
static void normalize_error(const char *in, char *out, size_t cap)
{
    if (strcmp(in, "DEVICE_NOT_FOUND") == 0) {
        strlcpy(out, "device_denied", cap);
        return;
    }
    size_t i = 0;
    for (; in[i] && i + 1 < cap; i++) {
        out[i] = (char)tolower((unsigned char)in[i]);
    }
    out[i] = 0;
}

static void handle_message(const char *topic, char *buf, size_t len)
{
    const size_t plen = strlen(s_topic_mine);
    const char *suffix = (strncmp(topic, s_topic_mine, plen) == 0) ? topic + plen : NULL;

    if (suffix && strcmp(suffix, "result") == 0) {
        cJSON *j = cJSON_ParseWithLength(buf, len);
        const char *rid = ctl_json_str(j, "requestID");
        if (j && s_wait_req_id[0] && strcmp(rid, s_wait_req_id) == 0) {
            const char *st = ctl_json_str(j, "status");
            s_result_ok = (strcmp(st, "success") == 0 || strcmp(st, "succeeded") == 0);
            normalize_error(ctl_json_str(j, "error"), s_result_err, sizeof(s_result_err));
            const char *src = ctl_json_str(j, "state_source");
            strlcpy(s_result_src, src[0] ? src : "driver", sizeof(s_result_src));
            ESP_LOGI(TAG, "<- result %s status=%s%s%s", rid, st,
                     s_result_err[0] ? " error=" : "", s_result_err);
            xEventGroupSetBits(s_eg, BIT_RESULT);
        } else {
            ESP_LOGW(TAG, "Bo qua result khong khop lenh dang cho (requestID=%s)", rid);
        }
        cJSON_Delete(j);
        free(buf);
        return;
    }

    if (suffix && strcmp(suffix, "listDevice") == 0) {
        if (s_list_req_id[0] && strstr(buf, s_list_req_id) != NULL && s_list_buf == NULL) {
            s_list_buf = buf;   /* chuyen quyen so huu cho gw_bridge_fetch_devices */
            s_list_len = len;
            xEventGroupSetBits(s_eg, BIT_LIST);
        } else if (s_msg_cb) {
            s_msg_cb(GW_MSG_LIST_PUSH, buf, len);
        } else {
            free(buf);
        }
        return;
    }

    if (strcmp(topic, GW_TOPIC_EVENT) == 0 && s_msg_cb) {
        s_msg_cb(GW_MSG_EVENT, buf, len);
        return;
    }
    free(buf);
}

static void mqtt_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    esp_mqtt_event_handle_t ev = (esp_mqtt_event_handle_t)data;

    switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED: {
        s_connected = true;
        ESP_LOGI(TAG, "Da noi broker gateway %s (%s)", s_cur_mac, s_uri);
        char t[96];
        snprintf(t, sizeof(t), "%s#", s_topic_mine);
        esp_mqtt_client_subscribe(s_client, t, 1);
        esp_mqtt_client_subscribe(s_client, GW_TOPIC_EVENT, 0);
        xEventGroupSetBits(s_eg, BIT_CONNECTED);
        if (s_conn_cb) {
            s_conn_cb();
        }
        break;
    }
    case MQTT_EVENT_DISCONNECTED:
        if (s_connected) {
            ESP_LOGW(TAG, "Mat ket noi broker gateway %s", s_cur_mac);
        }
        s_connected = false;
        xEventGroupClearBits(s_eg, BIT_CONNECTED);
        break;

    case MQTT_EVENT_PUBLISHED:
        s_puback_msg_id = ev->msg_id;
        xEventGroupSetBits(s_eg, BIT_PUBACK);
        break;

    case MQTT_EVENT_DATA:
        if (ev->current_data_offset == 0) {
            free(s_rx);
            s_rx = NULL;
            s_rx_got = 0;
            s_rx_total = (size_t)ev->total_data_len;
            snprintf(s_rx_topic, sizeof(s_rx_topic), "%.*s", ev->topic_len, ev->topic);
            if (s_rx_total > MAX_INBOUND_BYTES) {
                ESP_LOGE(TAG, "Ban tin %u byte tren %s vuot tran %d KB - bo (gateway nen gui danh sach gon hon)",
                         (unsigned)s_rx_total, s_rx_topic, CONFIG_DEVICE_CONTROL_MAX_LIST_KB);
                break;
            }
            if (!ctl_mem_ok(s_rx_total + 1)) {
                ESP_LOGE(TAG, "Khong du SRAM nhan ban tin %u byte - bo de giu cho kenh thoai",
                         (unsigned)s_rx_total);
                break;
            }
            s_rx = ctl_alloc(s_rx_total + 1);
            if (s_rx == NULL) {
                ESP_LOGE(TAG, "Het bo nho cho ban tin %u byte", (unsigned)s_rx_total);
                break;
            }
        }
        if (s_rx == NULL || (size_t)ev->current_data_offset + ev->data_len > s_rx_total) {
            break;
        }
        memcpy(s_rx + ev->current_data_offset, ev->data, ev->data_len);
        s_rx_got += ev->data_len;
        if (s_rx_got >= s_rx_total) {
            s_rx[s_rx_total] = 0;
            char *buf = s_rx;
            s_rx = NULL;
            handle_message(s_rx_topic, buf, s_rx_total);
        }
        break;

    case MQTT_EVENT_ERROR:
        if (ev->error_handle && ev->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
            ESP_LOGE(TAG, "Broker gateway %s tu choi ket noi (ma %d) - kiem tra GW_MQTT_USER/PASS",
                     s_cur_mac, ev->error_handle->connect_return_code);
        }
        break;

    default:
        break;
    }
}

/* ------------------------------------------------------------ chuyen gateway */

/* Bao dam dang noi toi gateway gw. Neu dang noi con khac thi dong roi noi sang. */
static bool connect_to(const gw_info_t *gw, uint32_t timeout_ms)
{
    char uri[sizeof(s_uri)];
    snprintf(uri, sizeof(uri), "mqtt://%s:%d", gw->ip, CONFIG_GW_MQTT_PORT);

    if (s_started && s_connected && strcmp(s_cur_mac, gw->mac) == 0 && strcmp(uri, s_uri) == 0) {
        return true;
    }
    if (s_started) {
        esp_mqtt_client_stop(s_client);
        s_started = false;
        s_connected = false;
    }
    xEventGroupClearBits(s_eg, BIT_CONNECTED);
    strlcpy(s_uri, uri, sizeof(s_uri));
    strlcpy(s_cur_mac, gw->mac, sizeof(s_cur_mac));
    esp_mqtt_client_set_uri(s_client, s_uri);
    if (esp_mqtt_client_start(s_client) != ESP_OK) {
        return false;
    }
    s_started = true;

    const EventBits_t b = xEventGroupWaitBits(s_eg, BIT_CONNECTED, pdFALSE, pdFALSE,
                                              pdMS_TO_TICKS(timeout_ms));
    if (!(b & BIT_CONNECTED)) {
        ESP_LOGW(TAG, "Khong noi duoc gateway %s (%s) trong %lu ms", gw->mac, gw->ip,
                 (unsigned long)timeout_ms);
        return false;
    }
    return true;
}

void gw_bridge_keep_alive_connection(void)
{
    /* Luon giu mot ket noi de nhan su kien (G4); neu gateway dang noi da mat
     * khoi bang thi chuyen sang con khac. */
    gw_info_t list[GW_MAX_GATEWAYS];
    const int n = gw_discovery_list(list, GW_MAX_GATEWAYS);
    if (n == 0) {
        if (s_started) {
            esp_mqtt_client_stop(s_client);
            s_started = false;
            s_connected = false;
            s_cur_mac[0] = 0;
        }
        return;
    }
    for (int i = 0; i < n; i++) {
        if (strcmp(list[i].mac, s_cur_mac) == 0) {
            connect_to(&list[i], CONNECT_TIMEOUT_MS);   /* van con: noi lai neu doi IP */
            return;
        }
    }
    connect_to(&list[0], CONNECT_TIMEOUT_MS);
}

/* ------------------------------------------------------------ gui */

static int publish_envelope(const char *topic, cJSON *payload, int qos, const char *target_mac)
{
    if (!s_connected) {
        cJSON_Delete(payload);
        return -1;
    }

    char bridge_id[64];
    int64_t now = ctl_time_now_ms();
    if (now < 0) {
        now = esp_timer_get_time() / 1000;
    }
    snprintf(bridge_id, sizeof(bridge_id), "%s-%lld-%lu", s_mac, (long long)now,
             (unsigned long)++s_bridge_seq);

    cJSON *env = cJSON_CreateObject();
    cJSON_AddStringToObject(env, "bridgeId", bridge_id);
    cJSON_AddStringToObject(env, "sourceGateway", s_mac);
    cJSON_AddStringToObject(env, "targetGateway", target_mac);
    cJSON_AddNumberToObject(env, "hopCount", 0);
    cJSON_AddItemToObject(env, "payload", payload);

    char *txt = cJSON_PrintUnformatted(env);
    cJSON_Delete(env);
    if (txt == NULL) {
        return -1;
    }
    ESP_LOGI(TAG, "-> [%s] %s %s", target_mac, topic, txt);
    const int msg_id = esp_mqtt_client_publish(s_client, topic, txt, 0, qos, 0);
    free(txt);
    return msg_id;
}

/* Khoi lenh chuan {requestID, typeMessage, dataMessage} - dung y nhu VIKA gui. */
static cJSON *standard_payload(const cJSON *cmd)
{
    cJSON *p = cJSON_CreateObject();
    const char *rid = ctl_json_str(cmd, "requestID");
    cJSON_AddStringToObject(p, "requestID", rid[0] ? rid : ctl_json_str(cmd, "command_id"));
    const char *tm = ctl_json_str(cmd, "typeMessage");
    cJSON_AddStringToObject(p, "typeMessage", tm[0] ? tm : "control");
    const cJSON *dm = cJSON_GetObjectItemCaseSensitive(cmd, "dataMessage");
    cJSON_AddItemToObject(p, "dataMessage", cJSON_Duplicate(dm, true));
    return p;
}

static bool build_command(const cJSON *cmd, const cat_entry_t *e, const char *trait,
                          const char *value, const char **topic, cJSON **payload,
                          char *err, size_t err_cap)
{
#if CONFIG_GW_ROUTE_SPEAKER_REQUEST
    /* speaker_communication.md muc 2.3: lenh di chung topic speakerRequest,
     * payload la nguyen khoi {requestID, typeMessage, dataMessage}. */
    (void)e; (void)trait; (void)value; (void)err; (void)err_cap;
    *topic = GW_TOPIC_REQUEST;
    *payload = standard_payload(cmd);
    return true;
#else
    if (e->conn == CAT_CONN_BLUETOOTH) {
        *topic = GW_TOPIC_TO_BLE;
        *payload = standard_payload(cmd);
        return true;
    }
    if (e->conn == CAT_CONN_ZIGBEE) {
        if (strcmp(trait, "traitOnOff") != 0) {
            strlcpy(err, "unsupported_trait", err_cap);
            return false;
        }
        char ep[12];
        snprintf(ep, sizeof(ep), "%ld", (long)e->child_int);
        cJSON *p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "commandType", strcmp(value, "On") == 0 ? "lighton" : "lightoff");
        cJSON_AddStringToObject(p, "deviceID", e->eui);   /* driver Zigbee dung EUI 64-bit */
        cJSON_AddStringToObject(p, "endpointID", ep);      /* chuoi, theo mau muc 4.4 */
        *topic = GW_TOPIC_TO_ZIGBEE;
        *payload = p;
        return true;
    }
    strlcpy(err, "unsupported_transport", err_cap);
    return false;
#endif
}

#if CONFIG_GW_RESULT_PUBACK
/* Cho bit, nhung voi PUBACK phai dung msg_id cua minh. */
static bool wait_puback(int msg_id, int64_t deadline_us)
{
    for (;;) {
        if (s_puback_msg_id == msg_id) {
            return true;
        }
        const int64_t left = deadline_us - esp_timer_get_time();
        if (left <= 0) {
            return false;
        }
        xEventGroupWaitBits(s_eg, BIT_PUBACK, pdTRUE, pdFALSE, pdMS_TO_TICKS(left / 1000 + 1));
    }
}
#endif

gw_exec_status_t gw_bridge_execute(const cJSON *cmd, const cat_entry_t *e,
                                   const char *trait, const char *value,
                                   uint32_t timeout_ms, char *err, size_t err_cap)
{
    err[0] = 0;
    const int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000;

    /* Gui toi DUNG gateway so huu thiet bi (tra loi listDevice chua no). */
    gw_info_t gw;
    if (!gw_discovery_find(e->gw_mac, &gw)) {
        ESP_LOGW(TAG, "Gateway %s so huu %s khong con trong LAN", e->gw_mac, e->id);
        strlcpy(err, "gateway_unavailable", err_cap);
        return GW_EXEC_UNAVAILABLE;
    }
    if (!connect_to(&gw, timeout_ms > CONNECT_TIMEOUT_MS ? CONNECT_TIMEOUT_MS : timeout_ms)) {
        strlcpy(err, "gateway_unavailable", err_cap);
        return GW_EXEC_UNAVAILABLE;
    }

    const char *topic = NULL;
    cJSON *payload = NULL;
    if (!build_command(cmd, e, trait, value, &topic, &payload, err, err_cap)) {
        return GW_EXEC_FAILED;
    }

    /* Gateway (G3) tra result theo requestID cua khoi lenh. */
    strlcpy(s_wait_req_id, ctl_json_str(payload, "requestID"), sizeof(s_wait_req_id));
    if (s_wait_req_id[0] == 0) {
        strlcpy(s_wait_req_id, ctl_json_str(cmd, "command_id"), sizeof(s_wait_req_id));
    }
    s_result_err[0] = 0;
    strlcpy(s_result_src, "driver", sizeof(s_result_src));
    s_puback_msg_id = -1;
    xEventGroupClearBits(s_eg, BIT_PUBACK | BIT_RESULT);

    const int msg_id = publish_envelope(topic, payload, 1, gw.mac);
    gw_exec_status_t st;

    if (msg_id < 0) {
        strlcpy(err, "gateway_unavailable", err_cap);
        st = GW_EXEC_UNAVAILABLE;
    } else {
#if CONFIG_GW_RESULT_WAIT
        const int64_t left = deadline - esp_timer_get_time();
        const EventBits_t b = xEventGroupWaitBits(s_eg, BIT_RESULT, pdTRUE, pdFALSE,
                                                  pdMS_TO_TICKS(left > 0 ? left / 1000 : 0));
        if (b & BIT_RESULT) {
            if (s_result_ok) {
                st = GW_EXEC_CONFIRMED;
            } else {
                strlcpy(err, s_result_err[0] ? s_result_err : "hardware_error", err_cap);
                st = GW_EXEC_FAILED;
            }
        } else {
            ESP_LOGW(TAG, "Gateway %s khong tra result trong han (puback=%s)", gw.mac,
                     s_puback_msg_id == msg_id ? "co" : "khong");
            st = GW_EXEC_NO_CONFIRM;
        }
#else
        st = wait_puback(msg_id, deadline) ? GW_EXEC_DELIVERED : GW_EXEC_NO_CONFIRM;
#endif
    }
    s_wait_req_id[0] = 0;
    return st;
}

esp_err_t gw_bridge_fetch_devices(const gw_info_t *gw, char **out, size_t *out_len, uint32_t timeout_ms)
{
    *out = NULL;
    *out_len = 0;
    if (!connect_to(gw, timeout_ms > CONNECT_TIMEOUT_MS ? CONNECT_TIMEOUT_MS : timeout_ms)) {
        return ESP_ERR_INVALID_STATE;
    }

    free(s_list_buf);
    s_list_buf = NULL;
    char rid[CTL_UUID_LEN];
    vika_uuid4(rid);
    strlcpy(s_list_req_id, rid, sizeof(s_list_req_id));
    xEventGroupClearBits(s_eg, BIT_LIST);

    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "command", "listDevice");
    cJSON_AddStringToObject(p, "requestID", rid);
    if (publish_envelope(GW_TOPIC_REQUEST, p, 1, gw->mac) < 0) {
        s_list_req_id[0] = 0;
        return ESP_FAIL;
    }

    const EventBits_t b = xEventGroupWaitBits(s_eg, BIT_LIST, pdTRUE, pdFALSE, pdMS_TO_TICKS(timeout_ms));
    s_list_req_id[0] = 0;
    if (!(b & BIT_LIST) || s_list_buf == NULL) {
        ESP_LOGW(TAG, "Gateway %s khong tra listDevice trong %lu ms", gw->mac, (unsigned long)timeout_ms);
        return ESP_ERR_TIMEOUT;
    }
    *out = s_list_buf;
    *out_len = s_list_len;
    s_list_buf = NULL;
    return ESP_OK;
}

/* ------------------------------------------------------------ khoi dong */

bool gw_bridge_is_connected(void)
{
    return s_connected;
}

const char *gw_bridge_speaker_mac(void)
{
    return s_mac;
}

const char *gw_bridge_last_state_source(void)
{
    return s_result_src;
}

esp_err_t gw_bridge_start(gw_msg_cb_t msg_cb, gw_connected_cb_t conn_cb, gw_table_changed_cb_t table_cb)
{
    if (s_client != NULL) {
        return ESP_OK;
    }
    s_msg_cb = msg_cb;
    s_conn_cb = conn_cb;

    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(s_mac, sizeof(s_mac), "%02X%02X%02X%02X%02X%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    snprintf(s_client_id, sizeof(s_client_id), "vika-speaker-%s", s_mac);
    snprintf(s_topic_mine, sizeof(s_topic_mine), "%s%s/", GW_TOPIC_SPEAKER_PREFIX, s_mac);

    s_eg = xEventGroupCreate();
    if (s_eg == NULL) {
        return ESP_ERR_NO_MEM;
    }

    /* URI tam; doi sang gateway that o connect_to(). Chua start. */
    strlcpy(s_uri, "mqtt://127.0.0.1:1883", sizeof(s_uri));
    const esp_mqtt_client_config_t cfg = {
        .broker.address.uri                  = s_uri,
        .credentials.username                = GW_MQTT_USER,
        .credentials.client_id               = s_client_id,
        .credentials.authentication.password = GW_MQTT_PASS,
        .session.keepalive                   = 30,
        .network.reconnect_timeout_ms        = 5000,
        .network.timeout_ms                  = 5000,
        .buffer.size                         = 1024,   /* ban tin lon hon duoc ghep lai */
        .buffer.out_size                     = 1024,   /* lenh + envelope ~600 byte */
        .task.priority                       = 3,
        .task.stack_size                     = 4096,
    };
    s_client = esp_mqtt_client_init(&cfg);
    if (s_client == NULL) {
        ESP_LOGE(TAG, "esp_mqtt_client_init that bai");
        return ESP_FAIL;
    }
    esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);

    ESP_LOGI(TAG, "Speaker MAC (sourceGateway) = %s, nghe %s#", s_mac, s_topic_mine);
    return gw_discovery_start(table_cb);
}
