/*
 * app_nvs.cpp — load/save persisted user configuration (namespace "thermo_cfg").
 */
#include "app_priv.h"

#include "esp_log.h"
#include "nvs_flash.h"
#include "nvs.h"

#define TAG "app_nvs"
#define NS  "thermo_cfg"

void app_config_defaults(app_config_t *cfg)
{
    cfg->mode          = THERMO_MODE_OFF;
    cfg->heat_set_c100 = CONFIG_THERMO_DEFAULT_HEAT_SET_C10 * 10;
    cfg->cool_set_c100 = CONFIG_THERMO_DEFAULT_COOL_SET_C10 * 10;
    cfg->deadband_c10  = CONFIG_THERMO_DEFAULT_DEADBAND_C10;
    cfg->offset_c100   = 0;
#if CONFIG_THERMO_DEFAULT_UNITS_FAHRENHEIT
    cfg->fahrenheit    = true;
#else
    cfg->fahrenheit    = false;
#endif
    cfg->min_off_s     = CONFIG_THERMO_MIN_OFF_S;
    cfg->min_on_s      = CONFIG_THERMO_MIN_ON_S;
    cfg->hp_reversing  = THERMO_HP_NONE;
    cfg->brightness    = 200;
    cfg->lang          = 0;   /* LANG_EN */
    cfg->fan_speed     = THERMO_FAN_AUTO;
#if CONFIG_THERMO_OCC_SOURCE_SENSOR
    cfg->occ_source    = OCC_SRC_SENSOR;
#else
    cfg->occ_source    = OCC_SRC_MANUAL;
#endif
    cfg->occ_manual_home = true;
    cfg->unocc_heat_c100 = CONFIG_THERMO_DEFAULT_UNOCC_HEAT_SET_C10 * 10;
    cfg->unocc_cool_c100 = CONFIG_THERMO_DEFAULT_UNOCC_COOL_SET_C10 * 10;

    /* fieldbus defaults */
#if CONFIG_FB_DEFAULT_PROTOCOL_BACNET
    cfg->fb_protocol   = FB_PROTO_BACNET;
#elif CONFIG_FB_DEFAULT_PROTOCOL_OFF
    cfg->fb_protocol   = FB_PROTO_OFF;
#else
    cfg->fb_protocol   = FB_PROTO_MODBUS;
#endif
    cfg->fb_baud       = CONFIG_FB_DEFAULT_BAUD;
    cfg->fb_parity     = CONFIG_FB_DEFAULT_PARITY;   /* 0 N,1 Odd,2 Even */
    cfg->fb_stop       = 1;
    cfg->mb_addr       = CONFIG_FB_DEFAULT_MB_ADDR;
    cfg->bac_dev_id    = CONFIG_FB_DEFAULT_BAC_DEV_ID;
    cfg->bac_mac       = CONFIG_FB_DEFAULT_BAC_MAC;
    cfg->bac_max_master= 127;
}

static void get_i32(nvs_handle_t h, const char *k, int *v)
{
    int32_t tmp;
    if (nvs_get_i32(h, k, &tmp) == ESP_OK) *v = (int)tmp;
}
static void get_u8b(nvs_handle_t h, const char *k, bool *v)
{
    uint8_t tmp;
    if (nvs_get_u8(h, k, &tmp) == ESP_OK) *v = tmp != 0;
}

int app_nvs_load(app_config_t *cfg)
{
    app_config_defaults(cfg);

    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) {
        ESP_LOGI(TAG, "no saved config; using defaults");
        return ESP_OK;
    }
    get_i32(h, "mode",     &cfg->mode);
    get_i32(h, "heat",     &cfg->heat_set_c100);
    get_i32(h, "cool",     &cfg->cool_set_c100);
    get_i32(h, "deadband", &cfg->deadband_c10);
    get_i32(h, "offset",   &cfg->offset_c100);
    get_u8b(h, "units_f",  &cfg->fahrenheit);
    get_i32(h, "min_off",  &cfg->min_off_s);
    get_i32(h, "min_on",   &cfg->min_on_s);
    get_i32(h, "hp",       &cfg->hp_reversing);
    get_i32(h, "bright",   &cfg->brightness);
    get_i32(h, "lang",     &cfg->lang);
    get_i32(h, "fan",      &cfg->fan_speed);
    get_i32(h, "occSrc",   &cfg->occ_source);
    get_u8b(h, "occHome",  &cfg->occ_manual_home);
    get_i32(h, "uHeat",    &cfg->unocc_heat_c100);
    get_i32(h, "uCool",    &cfg->unocc_cool_c100);
    /* fieldbus */
    get_i32(h, "fbProto",  &cfg->fb_protocol);
    get_i32(h, "fbBaud",   &cfg->fb_baud);
    get_i32(h, "fbPar",    &cfg->fb_parity);
    get_i32(h, "fbStop",   &cfg->fb_stop);
    get_i32(h, "mbAddr",   &cfg->mb_addr);
    get_i32(h, "bacId",    &cfg->bac_dev_id);
    get_i32(h, "bacMac",   &cfg->bac_mac);
    get_i32(h, "bacMaxM",  &cfg->bac_max_master);
    nvs_close(h);
    ESP_LOGI(TAG, "config loaded");
    return ESP_OK;
}

int app_nvs_save(const app_config_t *cfg)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    nvs_set_i32(h, "mode",     cfg->mode);
    nvs_set_i32(h, "heat",     cfg->heat_set_c100);
    nvs_set_i32(h, "cool",     cfg->cool_set_c100);
    nvs_set_i32(h, "deadband", cfg->deadband_c10);
    nvs_set_i32(h, "offset",   cfg->offset_c100);
    nvs_set_u8 (h, "units_f",  cfg->fahrenheit ? 1 : 0);
    nvs_set_i32(h, "min_off",  cfg->min_off_s);
    nvs_set_i32(h, "min_on",   cfg->min_on_s);
    nvs_set_i32(h, "hp",       cfg->hp_reversing);
    nvs_set_i32(h, "bright",   cfg->brightness);
    nvs_set_i32(h, "lang",     cfg->lang);
    nvs_set_i32(h, "fan",      cfg->fan_speed);
    nvs_set_i32(h, "occSrc",   cfg->occ_source);
    nvs_set_u8 (h, "occHome",  cfg->occ_manual_home ? 1 : 0);
    nvs_set_i32(h, "uHeat",    cfg->unocc_heat_c100);
    nvs_set_i32(h, "uCool",    cfg->unocc_cool_c100);
    nvs_set_i32(h, "fbProto",  cfg->fb_protocol);
    nvs_set_i32(h, "fbBaud",   cfg->fb_baud);
    nvs_set_i32(h, "fbPar",    cfg->fb_parity);
    nvs_set_i32(h, "fbStop",   cfg->fb_stop);
    nvs_set_i32(h, "mbAddr",   cfg->mb_addr);
    nvs_set_i32(h, "bacId",    cfg->bac_dev_id);
    nvs_set_i32(h, "bacMac",   cfg->bac_mac);
    nvs_set_i32(h, "bacMaxM",  cfg->bac_max_master);

    err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) ESP_LOGI(TAG, "config saved");
    return err;
}

void app_nvs_erase(void)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_all(h);
        nvs_commit(h);
        nvs_close(h);
    }
}
