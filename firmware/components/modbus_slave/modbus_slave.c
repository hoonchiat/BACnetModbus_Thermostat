/*
 * modbus_slave.c — Modbus RTU slave (server) over RS-485, on esp-modbus 1.x.
 *
 * esp-modbus owns the UART; we register three storage areas (input, holding,
 * discrete) backed by shadow buffers and run one sync task that:
 *   1. drains pending holding-register WRITE events and applies each — clamped
 *      via the pure fieldbus_map — back into g_state (hooks->apply);
 *   2. refreshes the read-only areas (input + discrete) from g_state every cycle;
 *   3. re-pulls the holding read-back from g_state ~1 Hz, so local UI/control
 *      changes are visible to the master without clobbering in-flight writes.
 *
 * Register map + scaling/clamps: docs/MODBUS.md and the host-tested fieldbus_map.
 *
 * Verified against esp-modbus v1.0.x (mbcontroller controller API). esp-modbus
 * 2.x uses a different handle-based API; keep idf_component.yml pinned to ^1.0.0.
 */
#include "modbus_slave.h"

#include "mbcontroller.h"
#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#define TAG "modbus_slave"

static modbus_slave_hooks_t s_hooks;
static void *s_handler;
static TaskHandle_t s_task;
static int s_uart_port;

/* Shadow storage mapped to the Modbus areas (register offsets match docs/MODBUS.md). */
static uint16_t s_input[FB_MB_INPUT_COUNT];
static uint16_t s_holding[FB_MB_HOLDING_COUNT];
static uint8_t  s_discrete;   /* 8 discrete inputs; bits 0..3 used */

static uart_parity_t map_parity(rs485_parity_t p)
{
    switch (p) {
        case RS485_PARITY_EVEN: return UART_PARITY_EVEN;
        case RS485_PARITY_ODD:  return UART_PARITY_ODD;
        default:                return UART_PARITY_DISABLE;
    }
}

/* Refresh the read-only areas (input registers + discrete inputs) from g_state. */
static void refresh_reads_ro(void)
{
    fb_point_t p;
    s_hooks.snapshot(&p);
    for (uint16_t a = 0; a < FB_MB_INPUT_COUNT; ++a)
        s_input[a] = fb_mb_input_read(&p, a, NULL);
    uint8_t d = 0;
    for (uint16_t b = 0; b < FB_MB_DISCRETE_COUNT; ++b)
        if (fb_mb_discrete_read(&p, b, NULL)) d |= (uint8_t)(1u << b);
    s_discrete = d;
}

/* Re-pull the holding read-back from g_state (slow, for local changes). */
static void resync_holding(void)
{
    fb_point_t p;
    s_hooks.snapshot(&p);
    for (uint16_t a = 0; a < FB_MB_HOLDING_COUNT; ++a)
        s_holding[a] = fb_mb_holding_read(&p, a, NULL);
}

/* Apply a master write of `n` holding regs starting at `off`, clamped, to g_state. */
static void apply_holding_write(uint16_t off, uint16_t n)
{
    fb_point_t p;
    s_hooks.snapshot(&p);
    for (uint16_t i = 0; i < n; ++i) {
        uint16_t a = off + i;
        if (a < FB_MB_HOLDING_COUNT)
            fb_mb_holding_write(&p, a, s_holding[a]);
    }
    s_hooks.apply(&p);
    /* reflect the clamped values back so a read-back shows what was accepted */
    for (uint16_t i = 0; i < n; ++i) {
        uint16_t a = off + i;
        if (a < FB_MB_HOLDING_COUNT)
            s_holding[a] = fb_mb_holding_read(&p, a, NULL);
    }
}

static void modbus_task(void *arg)
{
    (void)arg;
    resync_holding();                 /* seed command regs from current config */
    TickType_t last_resync = xTaskGetTickCount();

    for (;;) {
        /* 1. drain pending WRITE events (non-blocking, bounded) */
        mb_param_info_t info;
        for (int k = 0; k < 32 && mbc_slave_get_param_info(&info, 0) == ESP_OK; ++k) {
            if (info.type & MB_EVENT_HOLDING_REG_WR)
                apply_holding_write(info.mb_offset, info.size);
        }
        /* 2. refresh read-only areas from g_state */
        refresh_reads_ro();
        /* 3. slow holding read-back resync for local (UI/control) changes */
        if (xTaskGetTickCount() - last_resync > pdMS_TO_TICKS(1000)) {
            resync_holding();
            last_resync = xTaskGetTickCount();
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

int modbus_slave_start(const modbus_slave_config_t *cfg, const modbus_slave_hooks_t *hooks)
{
    if (!cfg || !hooks || !hooks->snapshot || !hooks->apply) return -1;
    s_hooks = *hooks;
    s_uart_port = cfg->uart_port;

    esp_err_t err = mbc_slave_init(MB_PORT_SERIAL_SLAVE, &s_handler);
    if (err != ESP_OK) { ESP_LOGE(TAG, "mbc_slave_init: %d", err); return err; }

    mb_communication_info_t comm = {0};
    comm.mode       = MB_MODE_RTU;
    comm.slave_addr = cfg->slave_addr;
    comm.port       = cfg->uart_port;
    comm.baudrate   = cfg->baud;
    comm.parity     = map_parity(cfg->parity);
    err = mbc_slave_setup(&comm);
    if (err != ESP_OK) { ESP_LOGE(TAG, "mbc_slave_setup: %d", err); return err; }

    /* Register the three storage areas (offsets 0-based, matching docs/MODBUS.md). */
    mb_register_area_descriptor_t a;
    a = (mb_register_area_descriptor_t){ .start_offset = 0, .type = MB_PARAM_INPUT,
                                         .address = s_input,   .size = sizeof(s_input) };
    mbc_slave_set_descriptor(a);
    a = (mb_register_area_descriptor_t){ .start_offset = 0, .type = MB_PARAM_HOLDING,
                                         .address = s_holding, .size = sizeof(s_holding) };
    mbc_slave_set_descriptor(a);
    a = (mb_register_area_descriptor_t){ .start_offset = 0, .type = MB_PARAM_DISCRETE,
                                         .address = &s_discrete, .size = sizeof(s_discrete) };
    mbc_slave_set_descriptor(a);

    err = mbc_slave_start();
    if (err != ESP_OK) { ESP_LOGE(TAG, "mbc_slave_start: %d", err); return err; }

    /* esp-modbus installed the UART driver; point it at our pins + RS-485 mode.
     * DE drives the transceiver via the UART's RTS line (HW turnaround); for an
     * auto-direction transceiver set de_gpio < 0 and we leave RTS unassigned. */
    int rts = (cfg->de_gpio >= 0) ? cfg->de_gpio : UART_PIN_NO_CHANGE;
    uart_set_pin(cfg->uart_port, cfg->tx_gpio, cfg->rx_gpio, rts, UART_PIN_NO_CHANGE);
    uart_set_mode(cfg->uart_port, UART_MODE_RS485_HALF_DUPLEX);
    /* NOTE: esp-modbus 1.x fixes 8 data bits and picks stop bits per Modbus
     * convention (2 when parity=none, else 1); cfg->stop_bits is not consumed here. */

    if (xTaskCreate(modbus_task, "mb_slave", 4096, NULL, 7, &s_task) != pdPASS) {
        ESP_LOGE(TAG, "task create failed");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "RTU slave up: addr=%u uart%d baud=%d parity=%d",
             cfg->slave_addr, cfg->uart_port, cfg->baud, (int)cfg->parity);
    return ESP_OK;
}

void modbus_slave_stop(void)
{
    if (s_task) { vTaskDelete(s_task); s_task = NULL; }
    mbc_slave_destroy();
    ESP_LOGI(TAG, "stopped");
}
