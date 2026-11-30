/*
 * modbus_slave.c — Modbus RTU slave over RS-485 (SCAFFOLD).
 *
 * Integration point: bind esp-modbus register areas to fieldbus_map. The esp-modbus
 * slave exposes parameter areas (MB_PARAM_INPUT / HOLDING / COIL / DISCRETE); map
 * each area onto the fieldbus_map registers so reads reflect g_state and writes are
 * clamped + applied.
 */
#include "modbus_slave.h"
#include "esp_log.h"
/* #include "mbcontroller.h"   // esp-modbus (managed component) — TODO(impl) */

#define TAG "modbus_slave"

static modbus_slave_hooks_t s_hooks;

int modbus_slave_start(const modbus_slave_config_t *cfg, const modbus_slave_hooks_t *hooks)
{
    if (!cfg || !hooks) return -1;
    s_hooks = *hooks;
    ESP_LOGI(TAG, "RTU slave addr=%u uart%d baud=%d", cfg->slave_addr, cfg->uart_port, cfg->baud);
    /* TODO(impl):
     *   mbc_slave_init(MB_PORT_SERIAL_SLAVE, &handle);
     *   mb_communication_info_t comm = { .mode=MB_MODE_RTU, .slave_addr=cfg->slave_addr,
     *       .port=cfg->uart_port, .baudrate=cfg->baud, .parity=map(cfg->parity) };
     *   mbc_slave_setup(&comm);
     *   // Describe register areas backed by shadow buffers; a poll task copies
     *   // g_state -> shadow (fb_mb_*_read) before serving, and on a write callback
     *   // validates via fb_mb_holding_write then s_hooks.apply().
     *   mbc_slave_set_descriptor(...);  mbc_slave_start();
     *   uart_set_pin(cfg->uart_port, tx, rx, de_as_rts, NO_CHANGE);
     *   uart_set_mode(cfg->uart_port, UART_MODE_RS485_HALF_DUPLEX);
     */
    (void)s_hooks;
    return 0;
}

void modbus_slave_stop(void)
{
    /* TODO(impl): mbc_slave_destroy(); */
    ESP_LOGI(TAG, "stopped");
}
