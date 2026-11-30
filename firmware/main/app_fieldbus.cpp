/*
 * app_fieldbus.cpp — fieldbus manager (SCAFFOLD).
 *
 * Replaces the Matter connectivity layer. Reads the selected protocol + bus
 * parameters from g_state and binds ONE stack (Modbus RTU slave or BACnet MS/TP
 * server) to the RS-485 UART. Both stacks share the same two hooks:
 *   - snapshot(): fill an fb_point_t from g_state (for reads),
 *   - apply():    commit an accepted, clamped write back into g_state.
 * The wire-format scaling/clamps live in the pure, host-tested fieldbus_map.
 */
#include "app_priv.h"

#include "esp_log.h"
#include "esp_system.h"

#include "fieldbus_map.h"
#include "rs485.h"
#include "modbus_slave.h"
#include "bacnet_mstp.h"

#define TAG "app_fieldbus"

/* RS-485 pin assignment comes from Kconfig (Component config → Fieldbus). */
#ifndef CONFIG_FB_UART_PORT
#define CONFIG_FB_UART_PORT 1
#endif
#ifndef CONFIG_FB_PIN_TX
#define CONFIG_FB_PIN_TX 4
#endif
#ifndef CONFIG_FB_PIN_RX
#define CONFIG_FB_PIN_RX 5
#endif
#ifndef CONFIG_FB_PIN_DE
#define CONFIG_FB_PIN_DE 15
#endif

/* ---- hooks shared by both stacks ----------------------------------------- */

void app_fieldbus_snapshot(fb_point_t *o)
{
    if (!o) return;
    app_lock();
    o->temp_c100       = g_state.temp_c100;
    o->humidity_pct100 = g_state.humidity_pct100;
    o->humidity_valid  = g_state.humidity_valid;
    o->fault           = g_state.fault;
    o->calling_heat    = g_state.calling_heat;
    o->calling_cool    = g_state.calling_cool;
    o->fan_on          = g_state.fan_on;
    o->occupied        = g_state.occupied;
    o->fw_version      = 0x0100;      /* v1.0 */
    o->mode            = g_state.cfg.mode;
    o->heat_set_c100   = g_state.cfg.heat_set_c100;
    o->cool_set_c100   = g_state.cfg.cool_set_c100;
    o->unocc_heat_c100 = g_state.cfg.unocc_heat_c100;
    o->unocc_cool_c100 = g_state.cfg.unocc_cool_c100;
    o->fan_speed       = g_state.cfg.fan_speed;
    o->deadband_c10    = g_state.cfg.deadband_c10;
    o->fahrenheit      = g_state.cfg.fahrenheit;
    o->occ_manual_home = g_state.cfg.occ_manual_home;
    o->occ_source      = g_state.cfg.occ_source;
    g_state.bus_online = true;        /* a read means the master is polling us */
    app_unlock();
}

void app_fieldbus_apply(const fb_point_t *w)
{
    if (!w) return;
    app_config_t snap;
    app_lock();
    g_state.cfg.mode            = w->mode;
    g_state.cfg.heat_set_c100   = w->heat_set_c100;
    g_state.cfg.cool_set_c100   = w->cool_set_c100;
    g_state.cfg.unocc_heat_c100 = w->unocc_heat_c100;
    g_state.cfg.unocc_cool_c100 = w->unocc_cool_c100;
    g_state.cfg.fan_speed       = w->fan_speed;
    g_state.cfg.deadband_c10    = w->deadband_c10;
    g_state.cfg.fahrenheit      = w->fahrenheit;
    g_state.cfg.occ_manual_home = w->occ_manual_home;
    g_state.cfg.occ_source      = w->occ_source;
    snap = g_state.cfg;
    app_unlock();
    app_nvs_save(&snap);              /* persist remote writes (debounce in Phase 1) */
}

static const modbus_slave_hooks_t MB_HOOKS = { app_fieldbus_snapshot, app_fieldbus_apply };
static const bacnet_mstp_hooks_t  BAC_HOOKS = { app_fieldbus_snapshot, app_fieldbus_apply };

/* ---- start --------------------------------------------------------------- */

static rs485_parity_t map_parity(int p)
{
    return p == 1 ? RS485_PARITY_ODD : p == 2 ? RS485_PARITY_EVEN : RS485_PARITY_NONE;
}

void app_fieldbus_start(void)
{
    app_lock();
    app_config_t c = g_state.cfg;
    app_unlock();

    if (c.fb_protocol == FB_PROTO_MODBUS) {
        modbus_slave_config_t mc = {
            .slave_addr = (uint8_t)c.mb_addr,
            .uart_port  = CONFIG_FB_UART_PORT,
            .tx_gpio    = CONFIG_FB_PIN_TX,
            .rx_gpio    = CONFIG_FB_PIN_RX,
            .de_gpio    = CONFIG_FB_PIN_DE,
            .baud       = c.fb_baud,
            .parity     = map_parity(c.fb_parity),
            .stop_bits  = c.fb_stop,
        };
        ESP_LOGI(TAG, "starting Modbus RTU slave");
        modbus_slave_start(&mc, &MB_HOOKS);
    } else if (c.fb_protocol == FB_PROTO_BACNET) {
        bacnet_mstp_config_t bc = {
            .device_id       = (uint32_t)c.bac_dev_id,
            .mac             = (uint8_t)c.bac_mac,
            .max_master      = (uint8_t)c.bac_max_master,
            .max_info_frames = 1,
            .uart_port       = CONFIG_FB_UART_PORT,
            .tx_gpio         = CONFIG_FB_PIN_TX,
            .rx_gpio         = CONFIG_FB_PIN_RX,
            .de_gpio         = CONFIG_FB_PIN_DE,
            .baud            = c.fb_baud,       /* MS/TP is 8N1 */
        };
        ESP_LOGI(TAG, "starting BACnet MS/TP server (Master node)");
        bacnet_mstp_start(&bc, &BAC_HOOKS);
    } else {
        ESP_LOGW(TAG, "fieldbus OFF — standalone thermostat only");
    }
}

void app_fieldbus_notify(void)
{
    /* TODO(phase3): drive BACnet COV / refresh the Modbus shadow proactively.
     * The polled read path already reflects g_state via app_fieldbus_snapshot. */
}

void app_fieldbus_factory_reset(void)
{
    ESP_LOGW(TAG, "factory reset: clearing saved config and rebooting");
    app_nvs_erase();
    esp_restart();
}
