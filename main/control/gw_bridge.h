#pragma once

/*
 * Cau noi speaker -> home gateway qua MQTT (speaker la CLIENT cua broker
 * Mosquitto tren gateway, dung co che lien gateway trong
 * gateway_communication.md muc 4.3-4.5).
 *
 * Moi ban tin gui di deu boc envelope lien gateway:
 *   {"bridgeId","sourceGateway":<MAC speaker>,"targetGateway":<MAC gateway>,
 *    "hopCount":0,"payload":{...}}
 *
 * Topic theo CHUAN document/speaker_communication.md (gateway da trien khai):
 *   gui  multipleGateway/speakerRequest           MOI yeu cau: listDevice (G1)
 *                                                 va lenh dieu khien (G2)
 *   nhan multipleGateway/speaker/<MAC>/listDevice  {requestID,status,encoding:"raw",data:[...]}
 *   nhan multipleGateway/speaker/<MAC>/result      {requestID,status,state_source?,error?}
 *   nhan multipleGateway/speaker/event             {eventType,deviceEUI,child,trait,value,...}
 *
 * Chi khi chon GW_ROUTE_DIRECT_DRIVER (gateway chua cai ban co chuan tren):
 *   gui  bridge/toZigbeeHandle, bridge/toBluetoothHandle
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"
#include "cJSON.h"
#include "device_catalogue.h"
#include "gw_discovery.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GW_TOPIC_REQUEST        "multipleGateway/speakerRequest"
#define GW_TOPIC_SPEAKER_PREFIX "multipleGateway/speaker/"
#define GW_TOPIC_EVENT          "multipleGateway/speaker/event"
#define GW_TOPIC_TO_ZIGBEE      "bridge/toZigbeeHandle"
#define GW_TOPIC_TO_BLE         "bridge/toBluetoothHandle"

typedef enum {
    GW_EXEC_CONFIRMED = 0,   /* gateway bao thanh cong (G3) */
    GW_EXEC_DELIVERED,       /* che do PUBACK: broker da nhan */
    GW_EXEC_FAILED,          /* gateway bao that bai, hoac lenh khong dich duoc */
    GW_EXEC_NO_CONFIRM,      /* da gui nhung khong nhan duoc ket qua trong han */
    GW_EXEC_UNAVAILABLE,     /* chua co gateway / MQTT chua noi */
} gw_exec_status_t;

typedef enum {
    GW_MSG_EVENT = 0,        /* multipleGateway/speaker/event */
    GW_MSG_LIST_PUSH,        /* listDevice gateway tu day ve, khong ai hoi */
} gw_msg_kind_t;

/** Ban tin tu gateway khong thuoc yeu cau nao. buf (PSRAM, ket thuc NUL) thuoc
 *  ve ham nhan - phai free(). Duoc goi tu task MQTT: chi nen day vao queue. */
typedef void (*gw_msg_cb_t)(gw_msg_kind_t kind, char *buf, size_t len);

/** Goi moi lan MQTT noi duoc toi gateway (de hoi lai danh muc). */
typedef void (*gw_connected_cb_t)(void);

/** Khoi tao client (chua noi) va bat dau nghe UDP. table_cb: bang gateway doi. */
esp_err_t gw_bridge_start(gw_msg_cb_t msg_cb, gw_connected_cb_t conn_cb, gw_table_changed_cb_t table_cb);

/** Dang co ket noi MQTT toi mot gateway nao do. */
bool gw_bridge_is_connected(void);

/** Giu mot ket noi thuong truc (de nhan su kien G4): noi lai / chuyen sang
 *  gateway khac neu gateway dang noi da mat. Goi khi bang gateway doi. */
void gw_bridge_keep_alive_connection(void);

/** MAC speaker dung lam sourceGateway (12 hex viet hoa). */
const char *gw_bridge_speaker_mac(void);

/**
 * Gui mot lenh VIKA toi gateway va cho ket qua theo CONFIG_GW_RESULT_*.
 * @param cmd    ban tin "command" cua VIKA (lay requestID/typeMessage/dataMessage)
 * @param e      dich trong danh muc
 * @param err    nhan ma loi ngan khi FAILED
 */
gw_exec_status_t gw_bridge_execute(const cJSON *cmd, const cat_entry_t *e,
                                   const char *trait, const char *value,
                                   uint32_t timeout_ms, char *err, size_t err_cap);

/** state_source gateway bao trong result cua lenh vua thuc thi ("driver" neu
 *  gateway khong ghi). Chi co nghia sau GW_EXEC_CONFIRMED. */
const char *gw_bridge_last_state_source(void);

/** Hoi listDevice (G1) cua MOT gateway (tu noi sang no neu can).
 *  Thanh cong: *out la buffer ket thuc NUL, nguoi goi free(). */
esp_err_t gw_bridge_fetch_devices(const gw_info_t *gw, char **out, size_t *out_len, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif
