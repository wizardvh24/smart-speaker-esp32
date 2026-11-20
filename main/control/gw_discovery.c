#include "gw_discovery.h"
#include "control_proto.h"
#include "vika_credentials.h"

#include <string.h>
#include <ctype.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
#include "cJSON.h"

#ifndef GW_FALLBACK_IP
#define GW_FALLBACK_IP ""
#endif
#ifndef GW_FALLBACK_MAC
#define GW_FALLBACK_MAC ""
#endif

static const char *TAG = "gw_disc";

#define UDP_PORT          41234
#define LOST_AFTER_US     (75LL * 1000 * 1000)   /* 5 x 15 s nhu HEARTBEAT_MAX_HOME_GATEWAY */

typedef struct {
    gw_info_t info;
    int64_t   last_seen_us;
    bool      used;
} gw_slot_t;

static SemaphoreHandle_t     s_lock;
static gw_slot_t             s_tab[GW_MAX_GATEWAYS];
static gw_table_changed_cb_t s_cb;

bool gw_normalize_mac(const char *in, char out[13])
{
    int n = 0;
    for (const char *p = in; p && *p; p++) {
        if (*p == ':' || *p == '-') {
            continue;
        }
        if (!isxdigit((unsigned char)*p) || n >= 12) {
            return false;
        }
        out[n++] = (char)toupper((unsigned char)*p);
    }
    out[n] = 0;
    return n == 12;
}

int gw_discovery_list(gw_info_t *out, int max)
{
    int n = 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < GW_MAX_GATEWAYS && n < max; i++) {
        if (s_tab[i].used) {
            out[n++] = s_tab[i].info;
        }
    }
    xSemaphoreGive(s_lock);
    return n;
}

bool gw_discovery_find(const char *mac, gw_info_t *out)
{
    bool found = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < GW_MAX_GATEWAYS; i++) {
        if (s_tab[i].used && strcmp(s_tab[i].info.mac, mac) == 0) {
            *out = s_tab[i].info;
            found = true;
            break;
        }
    }
    xSemaphoreGive(s_lock);
    return found;
}

/* Them / cap nhat mot gateway. @return true neu bang doi (moi, hoac doi IP). */
static bool upsert(const gw_info_t *gw)
{
    bool changed = false;
    bool full = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int slot = -1, free_slot = -1;
    for (int i = 0; i < GW_MAX_GATEWAYS; i++) {
        if (s_tab[i].used && strcmp(s_tab[i].info.mac, gw->mac) == 0) {
            slot = i;
            break;
        }
        if (!s_tab[i].used && free_slot < 0) {
            free_slot = i;
        }
    }
    if (slot >= 0) {
        if (strcmp(s_tab[slot].info.ip, gw->ip) != 0) {
            strlcpy(s_tab[slot].info.ip, gw->ip, sizeof(s_tab[slot].info.ip));
            changed = true;
        }
        /* Muc du phong nghe duoc qua UDP: van giu la co dinh, chi cap nhat IP */
        s_tab[slot].last_seen_us = esp_timer_get_time();
    } else if (free_slot >= 0) {
        s_tab[free_slot].info = *gw;
        s_tab[free_slot].last_seen_us = esp_timer_get_time();
        s_tab[free_slot].used = true;
        changed = true;
    } else {
        full = true;
    }
    xSemaphoreGive(s_lock);

    if (full) {
        static bool warned;
        if (!warned) {
            ESP_LOGW(TAG, "Bang gateway day (%d) - bo qua %s", GW_MAX_GATEWAYS, gw->mac);
            warned = true;
        }
    } else if (changed) {
        ESP_LOGI(TAG, "Gateway %s tai %s (%s)", gw->mac, gw->ip,
                 gw->from_udp ? "UDP discovery" : "du phong cau hinh");
    }
    return changed;
}

/* Xoa gateway UDP im lang qua 75 s. @return true neu co xoa. */
static bool expire(void)
{
    bool changed = false;
    const int64_t now = esp_timer_get_time();
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < GW_MAX_GATEWAYS; i++) {
        if (s_tab[i].used && s_tab[i].info.from_udp && now - s_tab[i].last_seen_us > LOST_AFTER_US) {
            ESP_LOGW(TAG, "Mat gateway %s (%s): qua 75 s khong nghe thay", s_tab[i].info.mac,
                     s_tab[i].info.ip);
            s_tab[i].used = false;
            changed = true;
        }
    }
    xSemaphoreGive(s_lock);
    return changed;
}

static bool handle_packet(const char *buf, int len, const struct sockaddr_in *from)
{
    cJSON *j = cJSON_ParseWithLength(buf, (size_t)len);
    if (j == NULL) {
        return false;
    }
    gw_info_t gw = { .from_udp = true };
    const char *type = ctl_json_str(j, "DEVICETYPE");
    const char *ip   = ctl_json_str(j, "IP");
    const bool mac_ok = gw_normalize_mac(ctl_json_str(j, "MAC"), gw.mac);

    if (strcmp(type, "homeGateway") != 0 || !mac_ok) {
        cJSON_Delete(j);
        return false;
    }
    if (ip[0]) {
        strlcpy(gw.ip, ip, sizeof(gw.ip));
    } else {
        inet_ntoa_r(from->sin_addr, gw.ip, sizeof(gw.ip));
    }
    cJSON_Delete(j);
    return upsert(&gw);
}

static void discovery_task(void *arg)
{
    (void)arg;
    int sock = -1;
    char buf[384];

    for (;;) {
        if (sock < 0) {
            sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (sock >= 0) {
                int yes = 1;
                setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
                struct sockaddr_in addr = {
                    .sin_family = AF_INET,
                    .sin_port = htons(UDP_PORT),
                    .sin_addr.s_addr = htonl(INADDR_ANY),
                };
                struct timeval tv = { .tv_sec = 5, .tv_usec = 0 };
                setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
                if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
                    ESP_LOGE(TAG, "bind UDP %d that bai (errno %d)", UDP_PORT, errno);
                    close(sock);
                    sock = -1;
                } else {
                    ESP_LOGI(TAG, "Dang nghe moi gateway tren UDP %d", UDP_PORT);
                }
            }
            if (sock < 0) {
                vTaskDelay(pdMS_TO_TICKS(5000));
                continue;
            }
        }

        bool changed = false;
        struct sockaddr_in from;
        socklen_t flen = sizeof(from);
        const int n = recvfrom(sock, buf, sizeof(buf) - 1, 0, (struct sockaddr *)&from, &flen);
        if (n > 0) {
            buf[n] = 0;
            changed = handle_packet(buf, n, &from);
        } else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
            close(sock);
            sock = -1;
            continue;
        }

        changed |= expire();
        if (changed && s_cb) {
            s_cb();
        }
    }
}

esp_err_t gw_discovery_start(gw_table_changed_cb_t cb)
{
    if (s_lock != NULL) {
        return ESP_OK;
    }
    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }
    s_cb = cb;

    if (GW_FALLBACK_IP[0]) {
        gw_info_t fb = { .from_udp = false };
        strlcpy(fb.ip, GW_FALLBACK_IP, sizeof(fb.ip));
        if (gw_normalize_mac(GW_FALLBACK_MAC, fb.mac)) {
            upsert(&fb);
        } else {
            ESP_LOGW(TAG, "GW_FALLBACK_MAC khong hop le - bo qua gateway du phong %s", GW_FALLBACK_IP);
        }
    }
    if (xTaskCreate(discovery_task, "gw_disc", 3072, NULL, 3, NULL) != pdPASS) {
        return ESP_FAIL;
    }
    if (s_cb) {
        s_cb();   /* co the da co gateway du phong */
    }
    return ESP_OK;
}
