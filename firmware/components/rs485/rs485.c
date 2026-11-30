/*
 * rs485.c — half-duplex RS-485 transport over a UART with DE/RE direction.
 *
 * Used by the BACnet MS/TP datalink (Phase 2) for raw byte I/O. The Modbus path
 * does NOT use this — esp-modbus owns and configures the UART itself.
 *
 * RS-485 half-duplex mode drives the transceiver DE via the UART's RTS line in
 * hardware, so the TX turnaround is automatic (no manual GPIO toggle needed).
 * For an auto-direction transceiver set de_gpio < 0 and the UART runs in plain
 * mode.
 */
#include "rs485.h"
#include "freertos/FreeRTOS.h"
#include "driver/uart.h"
#include "esp_log.h"

#define TAG "rs485"

static int s_port = -1;

static uart_parity_t map_parity(rs485_parity_t p)
{
    switch (p) {
        case RS485_PARITY_EVEN: return UART_PARITY_EVEN;
        case RS485_PARITY_ODD:  return UART_PARITY_ODD;
        default:                return UART_PARITY_DISABLE;
    }
}

int rs485_init(const rs485_config_t *cfg)
{
    if (!cfg) return -1;
    s_port = cfg->uart_port;

    uart_config_t uc = {
        .baud_rate = cfg->baud,
        .data_bits = UART_DATA_8_BITS,
        .parity    = map_parity(cfg->parity),
        .stop_bits = (cfg->stop_bits == 2) ? UART_STOP_BITS_2 : UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    esp_err_t err = uart_driver_install(cfg->uart_port, 512, 512, 0, NULL, 0);
    if (err != ESP_OK) { ESP_LOGE(TAG, "driver_install: %d", err); return err; }
    err = uart_param_config(cfg->uart_port, &uc);
    if (err != ESP_OK) { ESP_LOGE(TAG, "param_config: %d", err); return err; }

    int rts = (cfg->de_gpio >= 0) ? cfg->de_gpio : UART_PIN_NO_CHANGE;
    uart_set_pin(cfg->uart_port, cfg->tx_gpio, cfg->rx_gpio, rts, UART_PIN_NO_CHANGE);
    if (cfg->de_gpio >= 0)
        uart_set_mode(cfg->uart_port, UART_MODE_RS485_HALF_DUPLEX);

    ESP_LOGI(TAG, "init uart%d tx=%d rx=%d de=%d %d-8%c%d", cfg->uart_port,
             cfg->tx_gpio, cfg->rx_gpio, cfg->de_gpio, cfg->baud,
             cfg->parity == RS485_PARITY_EVEN ? 'E'
           : cfg->parity == RS485_PARITY_ODD  ? 'O' : 'N', cfg->stop_bits);
    return 0;
}

int rs485_write(const uint8_t *buf, size_t len)
{
    if (s_port < 0 || !buf) return -1;
    int w = uart_write_bytes(s_port, (const char *)buf, len);
    uart_wait_tx_done(s_port, pdMS_TO_TICKS(100));   /* let DE release after the last byte */
    return w;
}

int rs485_read(uint8_t *buf, size_t len, int timeout_ms)
{
    if (s_port < 0 || !buf) return -1;
    return uart_read_bytes(s_port, buf, len, pdMS_TO_TICKS(timeout_ms));
}

void rs485_deinit(void)
{
    if (s_port >= 0) { uart_driver_delete(s_port); s_port = -1; }
    ESP_LOGI(TAG, "deinit");
}
