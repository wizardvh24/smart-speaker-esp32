#include "wifi_manager.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include "sdkconfig.h"


static const char *TAG = "WIFI";

#define WIFI_SSID       "SHK_T"
#define WIFI_PASSWORD   "1234567800"


#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1

#define WIFI_MAX_RETRY     10

/* Ten cac che do bao mat, de doi chieu voi threshold.authmode */
static const char *authmode_name(wifi_auth_mode_t m)
{
    switch (m) {
        case WIFI_AUTH_OPEN:            return "OPEN";
        case WIFI_AUTH_WEP:             return "WEP";
        case WIFI_AUTH_WPA_PSK:         return "WPA_PSK";
        case WIFI_AUTH_WPA2_PSK:        return "WPA2_PSK";
        case WIFI_AUTH_WPA_WPA2_PSK:    return "WPA_WPA2_PSK";
        case WIFI_AUTH_WPA3_PSK:        return "WPA3_PSK";
        case WIFI_AUTH_WPA2_WPA3_PSK:   return "WPA2_WPA3_PSK";
        case WIFI_AUTH_WAPI_PSK:        return "WAPI_PSK";
        default:                        return "KHAC";
    }
}

/*
 * Quet va in ra tat ca AP board nhin thay. Chi goi khi da that bai ket noi
 * (quet trong luc dang connect se xung dot). Dung de biet: co thay SSID khong,
 * song manh bao nhieu, kenh nao, bao mat gi.
 */
static void wifi_scan_report(void)
{
    ESP_LOGW(TAG, "===== QUET CHAN DOAN: cac mang board nhin thay =====");

    wifi_scan_config_t scan_cfg = { .show_hidden = true };
    if (esp_wifi_scan_start(&scan_cfg, true) != ESP_OK) {
        ESP_LOGE(TAG, "Quet that bai");
        return;
    }

    uint16_t count = 0;
    esp_wifi_scan_get_ap_num(&count);
    if (count == 0) {
        ESP_LOGE(TAG, "Khong thay BAT KY mang 2.4GHz nao -> kiem tra anten/phan cung");
        return;
    }
    if (count > 20) count = 20;

    wifi_ap_record_t *recs = calloc(count, sizeof(wifi_ap_record_t));
    if (recs == NULL) {
        return;
    }
    esp_wifi_scan_get_ap_records(&count, recs);

    bool found = false;
    for (int i = 0; i < count; i++) {
        const bool is_target = (strcmp((const char *)recs[i].ssid, WIFI_SSID) == 0);
        if (is_target) found = true;
        ESP_LOGW(TAG, "  %c SSID='%s' RSSI=%d dBm kenh=%d bao_mat=%s",
                 is_target ? '>' : ' ',
                 (const char *)recs[i].ssid, recs[i].rssi,
                 recs[i].primary, authmode_name(recs[i].authmode));
    }
    free(recs);

    if (!found) {
        ESP_LOGE(TAG, "KHONG thay '%s' trong danh sach tren.", WIFI_SSID);
        ESP_LOGE(TAG, "  -> Sai ten SSID, hoac AP chi phat 5GHz, hoac ngoai vung phu song.");
    } else {
        ESP_LOGW(TAG, "Thay '%s'. Neu RSSI yeu hon -75 dBm thi song qua yeu,", WIFI_SSID);
        ESP_LOGW(TAG, "  AP se bo qua frame auth -> dung reason=2 nhu dang gap. Hay dua board lai gan AP.");
    }
    ESP_LOGW(TAG, "====================================================");
}





static EventGroupHandle_t wifi_event_group;

static int retry_count = 0;


/* ============================================================
 * Wi-Fi event handler
 * ============================================================ */

static void wifi_event_handler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data)
{
    if (event_base == WIFI_EVENT &&
        event_id == WIFI_EVENT_STA_START) {

        ESP_LOGI(TAG, "Wi-Fi started");

        esp_wifi_connect();

    } else if (
        event_base == WIFI_EVENT &&
        event_id == WIFI_EVENT_STA_DISCONNECTED) {

        /* Ma ly do cho biet chinh xac that bai o dau:
         *   201 NO_AP_FOUND          -> khong thay SSID (sai ten, ngoai vung,
         *                               hoac AP chi phat 5GHz - ESP32 chi 2.4GHz)
         *   202 AUTH_FAIL / 15 HANDSHAKE_TIMEOUT / 205 CONNECTION_FAIL -> sai mat khau
         *   Bang day du: esp_wifi_types.h, enum wifi_err_reason_t
         */
        const wifi_event_sta_disconnected_t *disc =
            (const wifi_event_sta_disconnected_t *)event_data;
        const int reason = (disc != NULL) ? (int)disc->reason : -1;

        if (retry_count < WIFI_MAX_RETRY) {

            retry_count++;

            ESP_LOGW(
                TAG,
                "Disconnected (SSID='%s', reason=%d), retry %d/%d",
                WIFI_SSID,
                reason,
                retry_count,
                WIFI_MAX_RETRY
            );

            esp_wifi_connect();

        } else {

            ESP_LOGE(TAG, "Wi-Fi connection failed (SSID='%s', reason=%d)",
                     WIFI_SSID, reason);
            if (reason == 201) {
                ESP_LOGE(TAG, "  -> Khong tim thay mang '%s'. Kiem tra ten SSID, "
                              "vung phu song, va AP phai phat 2.4GHz.", WIFI_SSID);
            } else if (reason == 202 || reason == 15 || reason == 205) {
                ESP_LOGE(TAG, "  -> Sai mat khau WiFi.");
            }

            xEventGroupSetBits(
                wifi_event_group,
                WIFI_FAIL_BIT
            );
        }

    } else if (
        event_base == IP_EVENT &&
        event_id == IP_EVENT_STA_GOT_IP) {

        ip_event_got_ip_t *event =
            (ip_event_got_ip_t *)event_data;

        retry_count = 0;

        /*
         * Tat tiet kiem dien WiFi. Mac dinh (MIN_MODEM) chip ngu giua cac beacon
         * nen ACK TCP ve tre ~100 ms; voi cua so TCP 5,7 KB thi uplink thoai
         * (32 KB/s) khong theo kip, RingBuffer mic day roi socket bi treo khi
         * ghi. Da do: ping toi loa 115 ms trong khi toi router 3 ms. Loa cam
         * dien nen khong can tiet kiem.
         */
#if CONFIG_WIFI_DISABLE_POWER_SAVE
        esp_wifi_set_ps(WIFI_PS_NONE);
#endif

        ESP_LOGI(
            TAG,
            "Got IP: " IPSTR,
            IP2STR(&event->ip_info.ip)
        );

        ESP_LOGI(
            TAG,
            "Netmask: " IPSTR,
            IP2STR(&event->ip_info.netmask)
        );

        ESP_LOGI(
            TAG,
            "Gateway: " IPSTR,
            IP2STR(&event->ip_info.gw)
        );

        xEventGroupSetBits(
            wifi_event_group,
            WIFI_CONNECTED_BIT
        );
    }
}


/* ============================================================
 * Initialize Wi-Fi
 * ============================================================ */

esp_err_t wifi_manager_init(void)
{
    /*
     * Initialize NVS.
     *
     * Wi-Fi uses NVS for persistent configuration.
     */
    esp_err_t ret = nvs_flash_init();

    if (
        ret == ESP_ERR_NVS_NO_FREE_PAGES ||
        ret == ESP_ERR_NVS_NEW_VERSION_FOUND
    ) {
        ESP_ERROR_CHECK(nvs_flash_erase());

        ret = nvs_flash_init();
    }

    ESP_ERROR_CHECK(ret);


    /*
     * Create TCP/IP network interface.
     */
    ESP_ERROR_CHECK(
        esp_netif_init()
    );


    /*
     * Create default event loop.
     */
    ESP_ERROR_CHECK(
        esp_event_loop_create_default()
    );


    /*
     * Create Wi-Fi STA interface.
     */
    esp_netif_create_default_wifi_sta();


    /*
     * Initialize Wi-Fi driver.
     */
    wifi_init_config_t cfg =
        WIFI_INIT_CONFIG_DEFAULT();

    ESP_ERROR_CHECK(
        esp_wifi_init(&cfg)
    );


    /*
     * Create event group.
     */
    wifi_event_group =
        xEventGroupCreate();


    /*
     * Register Wi-Fi events.
     */
    ESP_ERROR_CHECK(
        esp_event_handler_register(
            WIFI_EVENT,
            ESP_EVENT_ANY_ID,
            &wifi_event_handler,
            NULL
        )
    );


    /*
     * Register IP event.
     */
    ESP_ERROR_CHECK(
        esp_event_handler_register(
            IP_EVENT,
            IP_EVENT_STA_GOT_IP,
            &wifi_event_handler,
            NULL
        )
    );


    /*
     * Configure station.
     */
    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASSWORD,

            .threshold.authmode =
                WIFI_AUTH_WPA2_PSK,

            .pmf_cfg = {
                .capable = true,
                .required = false,
            },
        },
    };


    ESP_ERROR_CHECK(
        esp_wifi_set_mode(WIFI_MODE_STA)
    );


    ESP_ERROR_CHECK(
        esp_wifi_set_config(
            WIFI_IF_STA,
            &wifi_config
        )
    );


    ESP_ERROR_CHECK(
        esp_wifi_start()
    );


    ESP_LOGI(
        TAG,
        "Connecting to SSID: %s",
        WIFI_SSID
    );


    /*
     * Wait until connected or failed.
     */
    EventBits_t bits =
        xEventGroupWaitBits(
            wifi_event_group,
            WIFI_CONNECTED_BIT |
            WIFI_FAIL_BIT,
            pdFALSE,
            pdFALSE,
            portMAX_DELAY
        );


    if (bits & WIFI_CONNECTED_BIT) {

        ESP_LOGI(
            TAG,
            "Wi-Fi connected!"
        );

        return ESP_OK;
    }


    ESP_LOGE(
        TAG,
        "Unable to connect to Wi-Fi"
    );

    /* Da ngung retry nen quet duoc an toan: in ra board thuc su thay gi. */
    wifi_scan_report();

    return ESP_FAIL;
}