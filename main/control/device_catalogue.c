/*
 * Danh muc thiet bi - xem device_catalogue.h.
 *
 * Chi task control_channel goi vao module nay (moi su kien gateway cung duoc
 * chuyen ve task do), nen khong can mutex.
 */

#include "device_catalogue.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "catalogue";

#define NVS_NS       "vika_ctl"
#define NVS_KEY_CAT  "cat_v3"   /* v3: them gw_mac */
#define NVS_KEY_SZ   "cat_esz"

static const char *const KIND_STR[] = { "light", "socket", "fan" };

static cat_entry_t *s_entries  = NULL;   /* dung s_count phan tu */
static int          s_count    = 0;
static uint32_t     s_hash     = 0;
static bool         s_has_hash = false;
static uint32_t     s_version  = 0;
static bool         s_dirty    = false;
static uint32_t     s_revision[CAT_MAX_TARGETS];

/* ------------------------------------------------------------ tien ich */

static uint32_t fnv1a(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

/* Chep chuoi UTF-8, cat o ranh gioi ky tu neu qua dai. */
static void copy_utf8(char *dst, size_t cap, const char *src)
{
    if (cap == 0) {
        return;
    }
    if (src == NULL) {
        dst[0] = 0;
        return;
    }
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) {
            n--;   /* dang o giua mot ky tu nhieu byte: lui ve dau ky tu */
        }
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}

/* Gateway dung chuoi "null" cho truong trong. */
static const char *meaningful(const char *s)
{
    if (s == NULL || s[0] == 0 || strcasecmp(s, "null") == 0) {
        return NULL;
    }
    return s;
}

const char *catalogue_conn_str(cat_conn_t c)
{
    switch (c) {
    case CAT_CONN_BLUETOOTH: return "bluetooth";
    case CAT_CONN_ZIGBEE:    return "zigbee";
    case CAT_CONN_WIFI:      return "wifi";
    case CAT_CONN_GPIO:      return "gpio";
    default:                 return "other";
    }
}

static const char *transport_str(cat_conn_t c)
{
    return (c == CAT_CONN_BLUETOOTH) ? "ble" : catalogue_conn_str(c);
}

static cat_conn_t parse_conn(const char *s)
{
    if (strcasecmp(s, "bluetooth") == 0 || strcasecmp(s, "ble") == 0) return CAT_CONN_BLUETOOTH;
    if (strcasecmp(s, "zigbee") == 0) return CAT_CONN_ZIGBEE;
    if (strcasecmp(s, "wifi") == 0)   return CAT_CONN_WIFI;
    if (strcasecmp(s, "gpio") == 0)   return CAT_CONN_GPIO;
    return CAT_CONN_OTHER;
}

static uint8_t parse_trait(const char *name)
{
    if (strcmp(name, "traitOnOff") == 0)      return CAT_TRAIT_ONOFF;
    if (strcmp(name, "traitBrightness") == 0) return CAT_TRAIT_BRIGHTNESS;
    if (strcmp(name, "traitTempColor") == 0)  return CAT_TRAIT_TEMPCOLOR;
    if (strcmp(name, "traitColor") == 0)      return CAT_TRAIT_COLOR;
    return 0;   /* traitLevel... VIKA chua ho tro */
}

static uint8_t kind_from_type(const char *type)
{
    char low[48];
    size_t i;
    for (i = 0; type[i] && i < sizeof(low) - 1; i++) {
        low[i] = (char)tolower((unsigned char)type[i]);
    }
    low[i] = 0;
    if (strstr(low, "socket") || strstr(low, "plug")) return 1;
    if (strstr(low, "fan")) return 2;
    return 0;   /* den, cong tac, dimmer: tai la den */
}

/* Chuan hoa child theo quy uoc VIKA (muc 3.4): BLE "0x%04X", Zigbee so nguyen. */
static bool parse_child(cat_entry_t *e, const cJSON *child)
{
    long v;
    if (cJSON_IsNumber(child)) {
        v = (long)child->valuedouble;
    } else if (cJSON_IsString(child) && child->valuestring[0]) {
        char *end = NULL;
        v = strtol(child->valuestring, &end, 0);   /* nhan "0x0002" va "2" */
        if (end == NULL || *end != 0) {
            if (e->conn == CAT_CONN_BLUETOOTH || e->conn == CAT_CONN_ZIGBEE) {
                return false;
            }
            e->child_is_str = 1;   /* wifi/gpio/other: giu nguyen chuoi */
            copy_utf8(e->child_str, sizeof(e->child_str), child->valuestring);
            return true;
        }
    } else {
        return false;
    }

    if (e->conn == CAT_CONN_BLUETOOTH) {
        if (v < 0 || v > 0xFFFF) {
            return false;
        }
        e->child_is_str = 1;
        snprintf(e->child_str, sizeof(e->child_str), "0x%04lX", (unsigned long)v);
    } else {
        e->child_is_str = 0;
        e->child_int = (int32_t)v;
    }
    return true;
}

static void child_repr(const cat_entry_t *e, char *out, size_t cap)
{
    if (e->child_is_str) {
        snprintf(out, cap, "%s", e->child_str);
    } else {
        snprintf(out, cap, "%ld", (long)e->child_int);
    }
}

bool catalogue_child_matches(const cat_entry_t *e, const cJSON *child)
{
    if (e == NULL || child == NULL) {
        return false;
    }
    if (e->child_is_str) {
        return cJSON_IsString(child) && strcasecmp(child->valuestring, e->child_str) == 0;
    }
    return cJSON_IsNumber(child) && (int32_t)child->valuedouble == e->child_int;
}

/* ------------------------------------------------------------ DBTree -> dich */

typedef struct {
    cat_entry_t *v;
    int          n;
    int          cap;
} vec_t;

static cat_entry_t *vec_push(vec_t *vec)
{
    if (vec->n >= CAT_MAX_TARGETS) {
        return NULL;
    }
    if (vec->n == vec->cap) {
        const int ncap = vec->cap ? vec->cap * 2 : 8;
        cat_entry_t *nv = realloc(vec->v, sizeof(cat_entry_t) * (size_t)ncap);
        if (nv == NULL) {
            return NULL;
        }
        vec->v = nv;
        vec->cap = ncap;
    }
    cat_entry_t *e = &vec->v[vec->n];
    memset(e, 0, sizeof(*e));   /* ca padding = 0 de hash on dinh */
    return e;
}

static void add_device(vec_t *vec, const cJSON *dev, const char *gw_mac)
{
    const char *conn_s = ctl_json_str(dev, "connectivityType");
    const char *dev_id = meaningful(ctl_json_str(dev, "deviceID"));
    const char *eui    = meaningful(ctl_json_str(dev, "deviceEUI"));
    const char *dname  = meaningful(ctl_json_str(dev, "deviceName"));
    const char *room   = meaningful(ctl_json_str(dev, "deviceLocate"));

    if (dev_id == NULL) {
        dev_id = eui;
    }
    if (dev_id == NULL) {
        ESP_LOGW(TAG, "Bo qua thiet bi khong co deviceID/deviceEUI");
        return;
    }

    const cJSON *trait = cJSON_GetObjectItemCaseSensitive(dev, "deviceTrait");
    const cJSON *children = cJSON_GetObjectItemCaseSensitive(trait, "deviceChild");
    const int nchild = cJSON_IsArray(children) ? cJSON_GetArraySize(children)
                       : (cJSON_IsObject(children) ? 1 : 0);   /* addDevice dung object */

    for (int i = 0; i < nchild; i++) {
        const cJSON *ch = cJSON_IsArray(children) ? cJSON_GetArrayItem(children, i) : children;
        cat_entry_t *e = vec_push(vec);
        if (e == NULL) {
            ESP_LOGW(TAG, "Vuot %d dich (hoac het bo nho) - bo qua '%s' va cac nut sau",
                     CAT_MAX_TARGETS, dev_id);
            return;
        }
        e->conn = (uint8_t)parse_conn(conn_s);

        if (!parse_child(e, cJSON_GetObjectItemCaseSensitive(ch, "child"))) {
            ESP_LOGW(TAG, "Bo qua %s: child sai kieu cho %s", dev_id, conn_s);
            continue;
        }

        const cJSON *infos = cJSON_GetObjectItemCaseSensitive(ch, "childInfo");
        const cJSON *info;
        cJSON_ArrayForEach(info, infos) {
            e->traits |= parse_trait(ctl_json_str(info, "traitName"));
        }
        if (e->traits == 0) {
            continue;   /* cam bien / trait VIKA chua ho tro: khong ton cho trong 32 dich */
        }

        char crep[12];
        child_repr(e, crep, sizeof(crep));
        snprintf(e->id, sizeof(e->id), "%.27s_%s", dev_id, crep);
        copy_utf8(e->device_id, sizeof(e->device_id), dev_id);
        copy_utf8(e->eui, sizeof(e->eui), eui ? eui : dev_id);
        strlcpy(e->gw_mac, gw_mac, sizeof(e->gw_mac));
        copy_utf8(e->room, sizeof(e->room), room);
        e->kind = kind_from_type(ctl_json_str(dev, "deviceType"));

        /* Ten: thiet bi nhieu nut thi ghep ten nut de LLM phan biet duoc. */
        const char *cname = meaningful(ctl_json_str(ch, "childName"));
        char name[96];
        if (nchild > 1) {
            snprintf(name, sizeof(name), "%s %s", dname ? dname : dev_id, cname ? cname : crep);
        } else {
            snprintf(name, sizeof(name), "%s", cname ? cname : (dname ? dname : dev_id));
        }
        copy_utf8(e->name, sizeof(e->name), name);

        bool dup = false;
        for (int k = 0; k < vec->n; k++) {
            if (strcmp(vec->v[k].id, e->id) == 0) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            vec->n++;
        }
    }
}

static void commit(vec_t *vec, bool *changed)
{
    const int n = vec->n;
    const uint32_t h = fnv1a(vec->v, sizeof(cat_entry_t) * (size_t)n) ^ (uint32_t)n;
    const bool diff = !s_has_hash || h != s_hash;
    if (diff) {
        free(s_entries);
        s_entries = vec->v;   /* nhan luon bo nho cua vec, khong copy */
        vec->v = NULL;
        s_count = n;
        s_hash = h;
        s_has_hash = true;
        s_version++;
        s_dirty = true;
        memset(s_revision, 0, sizeof(s_revision));
        ESP_LOGI(TAG, "Danh muc doi: %d dich, catalogue_version=%lu", n, (unsigned long)s_version);
        for (int i = 0; i < n; i++) {
            ESP_LOGI(TAG, "  %-26s %-9s gw=%s traits=0x%x '%s'", s_entries[i].id,
                     catalogue_conn_str(s_entries[i].conn), s_entries[i].gw_mac,
                     s_entries[i].traits, s_entries[i].name);
        }
    }
    if (changed) {
        *changed = diff;
    }
}

/* ------------------------------------------------------------ quet JSON tho
 * Khong parse ca ban tin listDevice thanh mot cay (ton ~3 KB moi thiet bi).
 * Tim mang "data", roi cat tung object thiet bi ra parse rieng. */

static const char *skip_ws(const char *p, const char *end)
{
    while (p < end && isspace((unsigned char)*p)) p++;
    return p;
}

/* p tro vao '{' hoac '['. Tra ve con tro sau ky tu dong tuong ung, NULL neu cut. */
static const char *skip_value(const char *p, const char *end)
{
    int depth = 0;
    bool in_str = false;
    for (; p < end; p++) {
        const char c = *p;
        if (in_str) {
            if (c == '\\') {
                p++;
            } else if (c == '"') {
                in_str = false;
            }
            continue;
        }
        if (c == '"') {
            in_str = true;
        } else if (c == '{' || c == '[') {
            depth++;
        } else if (c == '}' || c == ']') {
            if (--depth == 0) {
                return p + 1;
            }
        }
    }
    return NULL;
}

/* Gia tri chuoi cua "key" o bat ky dau (dung cho truong "status" nho). */
static bool find_key_str(const char *msg, const char *end, const char *key, char *out, size_t cap)
{
    char pat[32];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *k = strstr(msg, pat);
    if (k == NULL || k >= end) return false;
    const char *p = skip_ws(k + strlen(pat), end);
    if (p >= end || *p != ':') return false;
    p = skip_ws(p + 1, end);
    if (p >= end || *p != '"') return false;
    p++;
    size_t n = 0;
    while (p < end && *p != '"' && n + 1 < cap) out[n++] = *p++;
    out[n] = 0;
    return true;
}

/* Tim '[' cua mang data. *is_string = true neu data la chuoi (ban nen). */
static const char *find_data_array(const char *msg, const char *end, bool *is_string)
{
    *is_string = false;
    const char *p = skip_ws(msg, end);
    if (p < end && *p == '[') {
        return p;   /* mang thiet bi tran */
    }
    for (const char *k = strstr(msg, "\"data\""); k && k < end; k = strstr(k + 6, "\"data\"")) {
        const char *q = skip_ws(k + 6, end);
        if (q >= end || *q != ':') continue;
        q = skip_ws(q + 1, end);
        if (q < end && *q == '[') return q;
        if (q < end && *q == '"') {
            *is_string = true;
            return NULL;
        }
    }
    return NULL;
}

static vec_t s_build;          /* danh muc dang dung lai tu cac gateway */
static bool  s_building;

esp_err_t catalogue_build_begin(void)
{
    free(s_build.v);
    memset(&s_build, 0, sizeof(s_build));
    s_building = true;
    return ESP_OK;
}

void catalogue_build_keep(const char *gw_mac)
{
    if (!s_building) {
        return;
    }
    for (int i = 0; i < s_count; i++) {
        if (strcmp(s_entries[i].gw_mac, gw_mac) != 0) {
            continue;
        }
        cat_entry_t *e = vec_push(&s_build);
        if (e == NULL) {
            return;
        }
        *e = s_entries[i];
        s_build.n++;
    }
}

void catalogue_build_commit(bool *changed)
{
    if (!s_building) {
        if (changed) *changed = false;
        return;
    }
    commit(&s_build, changed);
    free(s_build.v);   /* NULL neu commit da nhan */
    memset(&s_build, 0, sizeof(s_build));
    s_building = false;
}

int catalogue_count_for(const char *gw_mac)
{
    int n = 0;
    for (int i = 0; i < s_count; i++) {
        n += (strcmp(s_entries[i].gw_mac, gw_mac) == 0);
    }
    return n;
}

esp_err_t catalogue_build_add(const char *msg, size_t len, const char *gw_mac)
{
    if (!s_building) {
        return ESP_ERR_INVALID_STATE;
    }
    const char *end = msg + len;
    vec_t *vecp = &s_build;
    const int n0 = s_build.n;   /* loi giua chung thi bo het phan cua gateway nay */

    char status[16];
    if (find_key_str(msg, end, "status", status, sizeof(status)) && strcmp(status, "success") != 0) {
        ESP_LOGE(TAG, "Gateway %s tra listDevice status=%s", gw_mac, status);
        return ESP_FAIL;
    }
    /* speaker_communication.md muc 2.2: "encoding":"raw" + "data":[...] */
    char encoding[16];
    if (find_key_str(msg, end, "encoding", encoding, sizeof(encoding)) && strcmp(encoding, "raw") != 0) {
        ESP_LOGE(TAG, "Gateway %s gui listDevice encoding=%s - firmware chi nhan \"raw\"",
                 gw_mac, encoding);
        return ESP_ERR_NOT_SUPPORTED;
    }

    bool is_string = false;
    const char *arr = find_data_array(msg, end, &is_string);
    if (arr == NULL) {
        ESP_LOGE(TAG, "%s", is_string
                 ? "listDevice: data dang chuoi (nen) - firmware chi nhan mang JSON tho"
                 : "listDevice thieu truong data dang mang");
        return ESP_ERR_INVALID_RESPONSE;
    }

    const char *p = arr + 1;
    for (;;) {
        p = skip_ws(p, end);
        if (p < end && *p == ',') {
            p++;
            continue;
        }
        if (p >= end || *p == ']') {
            break;
        }
        if (*p != '{') {
            ESP_LOGE(TAG, "listDevice cua %s: phan tu khong phai object", gw_mac);
            vecp->n = n0;
            return ESP_ERR_INVALID_RESPONSE;
        }
        const char *obj_end = skip_value(p, end);
        if (obj_end == NULL) {
            ESP_LOGE(TAG, "listDevice cua %s bi cut giua chung", gw_mac);
            vecp->n = n0;
            return ESP_ERR_INVALID_RESPONSE;
        }
        cJSON *dev = cJSON_ParseWithLength(p, (size_t)(obj_end - p));
        if (dev != NULL) {
            add_device(vecp, dev, gw_mac);
            cJSON_Delete(dev);
        } else {
            ESP_LOGW(TAG, "Bo qua mot thiet bi khong parse duoc (het bo nho?)");
        }
        p = obj_end;
    }
    ESP_LOGI(TAG, "Gateway %s: %d dich", gw_mac, vecp->n - n0);
    return ESP_OK;
}

/* ------------------------------------------------------------ xuat cho VIKA */

static void cap_schema(jw_t *w, uint8_t trait)
{
    switch (trait) {
    case CAT_TRAIT_ONOFF:
        jw_raw(w, "{\"traitName\":\"traitOnOff\",\"value\":{\"type\":\"enum\",\"values\":[\"On\",\"Off\"]}}");
        break;
    case CAT_TRAIT_BRIGHTNESS:
        jw_raw(w, "{\"traitName\":\"traitBrightness\",\"value\":{\"type\":\"integer\",\"min\":0,\"max\":100,\"unit\":\"%\"}}");
        break;
    case CAT_TRAIT_TEMPCOLOR: {
        char s[128];
        snprintf(s, sizeof(s), "{\"traitName\":\"traitTempColor\",\"value\":{\"type\":\"integer\","
                 "\"min\":%d,\"max\":%d,\"unit\":\"K\"}}", CAT_TEMPCOLOR_MIN, CAT_TEMPCOLOR_MAX);
        jw_raw(w, s);
        break;
    }
    default:
        jw_raw(w, "{\"traitName\":\"traitColor\",\"value\":{\"type\":\"rgb\"}}");
        break;
    }
}

static void entry_write(jw_t *w, int idx)
{
    const cat_entry_t *e = &s_entries[idx];
    jw_raw(w, "{");
    jw_kv_str(w, "id", e->id, true);
    jw_kv_str(w, "name", e->name, true);
    if (e->room[0]) {
        jw_kv_str(w, "room", e->room, true);
    }
    jw_kv_str(w, "kind", KIND_STR[e->kind < 3 ? e->kind : 0], true);
    jw_kv_str(w, "transport", transport_str(e->conn), true);
    jw_kv_str(w, "connectivityType", catalogue_conn_str(e->conn), true);

    jw_key(w, "capabilities");
    jw_raw(w, "[");
    bool first = true;
    for (uint8_t t = CAT_TRAIT_ONOFF; t <= CAT_TRAIT_COLOR; t <<= 1) {
        if (e->traits & t) {
            if (!first) jw_raw(w, ",");
            cap_schema(w, t);
            first = false;
        }
    }
    jw_raw(w, "],\"state\":{},");
    jw_kv_int(w, "revision", (long)s_revision[idx], true);
    jw_raw(w, "\"online\":true,\"state_source\":\"driver\",");
    jw_kv_str(w, "deviceID", e->device_id, true);
    jw_kv_str(w, "deviceEUI", e->eui, true);
    if (e->child_is_str) {
        jw_kv_str(w, "child", e->child_str, false);
    } else {
        jw_kv_int(w, "child", (long)e->child_int, false);
    }
    jw_raw(w, "}");
}

int catalogue_write_devices(jw_t *w, size_t max_bytes)
{
    int added = 0;
    jw_key(w, "devices");
    jw_raw(w, "[");
    for (int i = 0; i < s_count; i++) {
        jw_t probe = { 0 };
        entry_write(&probe, i);
        if (w->len + probe.len + 2 + 1 > max_bytes) {   /* ",", "]" va NUL */
            ESP_LOGW(TAG, "Ban tin vuot %u byte: bo dich '%s'", (unsigned)max_bytes, s_entries[i].id);
            continue;
        }
        if (added > 0) {
            jw_raw(w, ",");
        }
        entry_write(w, i);
        added++;
    }
    jw_raw(w, "]");
    return added;
}

/* ------------------------------------------------------------ tra cuu */

uint32_t catalogue_version(void) { return s_version; }
int      catalogue_count(void)   { return s_count; }

const cat_entry_t *catalogue_find(const char *vika_id)
{
    for (int i = 0; vika_id && i < s_count; i++) {
        if (strcmp(s_entries[i].id, vika_id) == 0) {
            return &s_entries[i];
        }
    }
    return NULL;
}

const cat_entry_t *catalogue_find_hw(const char *eui, const cJSON *child)
{
    if (eui == NULL || !(cJSON_IsString(child) || cJSON_IsNumber(child))) {
        return NULL;
    }
    /* updateTrait cua gateway co the gui child khac kieu: so sanh theo gia tri so */
    const long v = cJSON_IsNumber(child) ? (long)child->valuedouble : strtol(child->valuestring, NULL, 0);
    for (int i = 0; i < s_count; i++) {
        const cat_entry_t *e = &s_entries[i];
        const long ev = e->child_is_str ? strtol(e->child_str, NULL, 0) : e->child_int;
        if ((strcasecmp(e->eui, eui) == 0 || strcasecmp(e->device_id, eui) == 0) && ev == v) {
            return e;
        }
    }
    return NULL;
}

uint32_t catalogue_bump_revision(const cat_entry_t *e)
{
    const int idx = (int)(e - s_entries);
    if (s_entries == NULL || idx < 0 || idx >= s_count) {
        return 0;
    }
    return ++s_revision[idx];
}

/* ------------------------------------------------------------ cache NVS */

esp_err_t catalogue_init(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        ESP_LOGI(TAG, "Chua co cache danh muc - cho gateway");
        return ESP_OK;
    }
    uint32_t esz = 0;
    size_t blen = 0;
    if (nvs_get_u32(h, NVS_KEY_SZ, &esz) == ESP_OK && esz == sizeof(cat_entry_t) &&
        nvs_get_blob(h, NVS_KEY_CAT, NULL, &blen) == ESP_OK && blen > 0 &&
        blen % sizeof(cat_entry_t) == 0 && blen <= sizeof(cat_entry_t) * CAT_MAX_TARGETS) {
        vec_t vec = { .v = ctl_alloc(blen), .n = (int)(blen / sizeof(cat_entry_t)) };
        vec.cap = vec.n;
        if (vec.v && nvs_get_blob(h, NVS_KEY_CAT, vec.v, &blen) == ESP_OK) {
            commit(&vec, NULL);
            s_dirty = false;   /* vua doc tu NVS ra, khong can ghi lai */
            ESP_LOGI(TAG, "Nap cache NVS: %d dich", s_count);
        }
        free(vec.v);
    } else if (esz != 0 && esz != sizeof(cat_entry_t)) {
        ESP_LOGW(TAG, "Cache NVS khac dinh dang firmware nay - bo qua");
    }
    nvs_close(h);
    return ESP_OK;
}

void catalogue_flush_cache_if_dirty(void)
{
    if (!s_dirty) {
        return;
    }
    s_dirty = false;   /* loi cung khong thu lai lien tuc; lan doi sau se ghi */

    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_u32(h, NVS_KEY_SZ, sizeof(cat_entry_t));
        if (err == ESP_OK) {
            err = (s_count > 0)
                  ? nvs_set_blob(h, NVS_KEY_CAT, s_entries, sizeof(cat_entry_t) * (size_t)s_count)
                  : nvs_erase_key(h, NVS_KEY_CAT);
            if (err == ESP_ERR_NVS_NOT_FOUND) {
                err = ESP_OK;
            }
        }
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        nvs_close(h);
    }
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Da luu cache danh muc (%d dich)", s_count);
    } else {
        ESP_LOGW(TAG, "Luu cache danh muc that bai: %s", esp_err_to_name(err));
    }
}
