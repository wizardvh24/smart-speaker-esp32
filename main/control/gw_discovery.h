#pragma once

/*
 * Tim TAT CA home gateway trong LAN: nghe goi UDP broadcast cong 41234 ma moi
 * gateway phat moi 10 s (gateway_communication.md muc 4.2):
 *   {"NAME":"homeGateway_A4B1...","IP":"192.168.1.100","MAC":"A4B1C2D3E4F5","DEVICETYPE":"homeGateway"}
 *
 * Moi gateway duoc doi xu nhu nhau: speaker giu bang toi da GW_MAX_GATEWAYS,
 * hoi danh sach thiet bi tu tung con va gui lenh toi dung con so huu thiet bi.
 * Gateway im lang qua 75 s bi xoa khoi bang (giong HEARTBEAT_MAX_HOME_GATEWAY).
 *
 * Speaker CHI NGHE, khong phat: neu phat DEVICETYPE homeGateway, cac gateway se
 * thu noi MQTT nguoc vao speaker (speaker khong co broker).
 *
 * GW_FALLBACK_IP/MAC trong vika_credentials.h (neu co) la mot muc co dinh
 * trong bang, dung khi UDP broadcast khong qua duoc mang.
 */

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GW_MAX_GATEWAYS 8

typedef struct {
    char ip[16];
    char mac[13];       /* 12 hex viet hoa, khong dau ':' */
    bool from_udp;      /* false = muc du phong co dinh */
} gw_info_t;

/** Goi (tu task UDP) khi bang gateway doi: them, mat, hoac doi IP.
 *  Chi nen day su kien vao queue, khong lam viec nang. */
typedef void (*gw_table_changed_cb_t)(void);

esp_err_t gw_discovery_start(gw_table_changed_cb_t cb);

/** Chep bang gateway hien tai. @return so gateway (<= max). */
int gw_discovery_list(gw_info_t *out, int max);

/** Tim gateway theo MAC. @return false neu khong co trong bang. */
bool gw_discovery_find(const char *mac, gw_info_t *out);

/** Chuan hoa MAC ve 12 hex viet hoa. @return false neu khong dung 12 hex. */
bool gw_normalize_mac(const char *in, char out[13]);

#ifdef __cplusplus
}
#endif
