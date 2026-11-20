#pragma once

/*
 * Danh muc thiet bi speaker khai bao voi VIKA.
 *
 * Nguon: listDevice cua home gateway (khung document/dvmessage.md, cay DBTree
 * deviceTrait/deviceChild). Moi deviceChild thanh mot "dich" VIKA voi
 * id = "<deviceID>_<child>" - dung quy uoc server tu dat khi tach nut
 * (dieukhienthietbi.html muc 3.3).
 *
 * Tiet kiem SRAM: bang chi cap phat dung so dich; listDevice duoc parse tung
 * thiet bi mot (khong dung ca cay JSON); data phai la mang JSON tho (khong nen).
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"
#include "cJSON.h"
#include "control_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CAT_MAX_TARGETS 32

#define CAT_TRAIT_ONOFF       (1u << 0)
#define CAT_TRAIT_BRIGHTNESS  (1u << 1)
#define CAT_TRAIT_TEMPCOLOR   (1u << 2)
#define CAT_TRAIT_COLOR       (1u << 3)

#define CAT_TEMPCOLOR_MIN 2700
#define CAT_TEMPCOLOR_MAX 6500

typedef enum {
    CAT_CONN_BLUETOOTH = 0,
    CAT_CONN_ZIGBEE,
    CAT_CONN_WIFI,
    CAT_CONN_GPIO,
    CAT_CONN_OTHER,
} cat_conn_t;

typedef struct {
    char    id[44];          /* id dich tren VIKA: deviceID_child */
    char    name[48];
    char    room[32];
    char    device_id[28];   /* deviceID vat ly */
    char    eui[24];         /* deviceEUI */
    char    gw_mac[13];      /* gateway so huu (tra loi listDevice) - lenh gui toi day */
    char    child_str[8];    /* BLE: "0x0002" */
    int32_t child_int;       /* Zigbee: endpoint */
    uint8_t conn;            /* cat_conn_t */
    uint8_t traits;          /* CAT_TRAIT_* */
    uint8_t kind;            /* 0 light, 1 socket, 2 fan */
    uint8_t child_is_str;
} cat_entry_t;

/** Nap ban cache trong NVS neu co. */
esp_err_t catalogue_init(void);

/*
 * Dung lai danh muc tu NHIEU gateway (moi gateway doi xu nhu nhau):
 *   catalogue_build_begin();
 *   voi moi gateway:  tra loi duoc -> catalogue_build_add(listDevice, gw_mac)
 *                     khong tra loi -> catalogue_build_keep(gw_mac)  (giu thiet bi cu)
 *   catalogue_build_commit(&changed);
 * Gateway khong con trong bang thi khong goi gi -> thiet bi cua no bi xoa.
 */
esp_err_t catalogue_build_begin(void);

/** Them thiet bi tu ban tin listDevice (khung dvmessage hoac mang tran; data
 *  phai la mang JSON) cua gateway gw_mac. */
esp_err_t catalogue_build_add(const char *msg, size_t len, const char *gw_mac);

/** Giu nguyen thiet bi cu cua gateway gw_mac (no khong tra loi lan nay). */
void catalogue_build_keep(const char *gw_mac);

/** Ket thuc. changed = true neu danh muc khac truoc -> version da tang. */
void catalogue_build_commit(bool *changed);

/** So thiet bi hien co cua mot gateway (de log). */
int catalogue_count_for(const char *gw_mac);

/** Ghi mang "devices" (dang khai bao phang cua VIKA). Dich nao lam vuot
 *  max_bytes thi bo qua. @return so dich da ghi. */
int catalogue_write_devices(jw_t *w, size_t max_bytes);

uint32_t           catalogue_version(void);
int                catalogue_count(void);
const cat_entry_t *catalogue_find(const char *vika_id);
const cat_entry_t *catalogue_find_hw(const char *eui, const cJSON *child);
const char        *catalogue_conn_str(cat_conn_t c);   /* "bluetooth", "zigbee"... */

/** Kiem tra child trong lenh co dung voi child da khai bao khong. */
bool catalogue_child_matches(const cat_entry_t *e, const cJSON *child);

/** Tang va tra ve revision trang thai cua dich (khong tinh vao catalogue_version). */
uint32_t catalogue_bump_revision(const cat_entry_t *e);

/** Ghi cache NVS neu co thay doi chua ghi. Chi goi khi audio dang ranh
 *  (ghi flash tat cache vai ms -> co the giat tieng). */
void catalogue_flush_cache_if_dirty(void);

#ifdef __cplusplus
}
#endif
