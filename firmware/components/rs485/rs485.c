/*
 * rs485.c — RS-485 half-duplex transport (SCAFFOLD).
 *
 * Integration point: fill these in against ESP-IDF's UART driver. The esp-modbus
 * component drives the UART itself (it only needs the port + pins + DE), so for
 * the Modbus path rs485_init mainly records the config and configures the DE
 * line; BACnet MS/TP uses rs485_write/rs485_read directly.
 */
#include "rs485.h"
#include "esp_log.h"
/* #include "driver/uart.h"  // TODO(impl) */
/* #include "driver/gpio.h"  // TODO(impl) */

#define TAG "rs485"

static rs485_config_t s_cfg;

int rs485_init(const rs485_config_t *cfg)
{
    if (!cfg) return -1;
    s_cfg = *cfg;
    ESP_LOGI(TAG, "init uart%d tx=%d rx=%d de=%d %d-%d%c%d",
             cfg->uart_port, cfg->tx_gpio, cfg->rx_gpio, cfg->de_gpio, cfg->baud,
             cfg->data_bits, cfg->parity == RS485_PARITY_EVEN ? 'E'
                           : cfg->parity == RS485_PARITY_ODD  ? 'O' : 'N',
             cfg->stop_bits);
    /* TODO(impl):
     *   uart_config_t uc = { .baud_rate=baud, .data_bits=UART_DATA_8_BITS,
     *       .parity=..., .stop_bits=..., .flow_ctrl=UART_HW_FLOWCTRL_DISABLE,
     *       .source_clk=UART_SCLK_DEFAULT };
     *   uart_driver_install(port, rx_buf, tx_buf, 0, NULL, 0);
     *   uart_param_config(port, &uc);
     *   uart_set_pin(port, tx, rx, de_gpio_as_RTS, UART_PIN_NO_CHANGE);
     *   uart_set_mode(port, UART_MODE_RS485_HALF_DUPLEX);   // HW DE via RTS
     * If de_gpio is a plain GPIO (not RTS-capable), toggle it manually in
     * rs485_write instead. */
    return 0;
}

int rs485_write(const uint8_t *buf, size_t len)
{
    (void)buf;
    /* TODO(impl): assert DE, uart_write_bytes(), uart_wait_tx_done(), release DE. */
    return (int)len;
}

int rs485_read(uint8_t *buf, size_t len, int timeout_ms)
{
    (void)buf; (void)len; (void)timeout_ms;
    /* TODO(impl): uart_read_bytes(port, buf, len, pdMS_TO_TICKS(timeout_ms)); */
    return 0;
}

void rs485_deinit(void)
{
    /* TODO(impl): uart_driver_delete(s_cfg.uart_port); */
    ESP_LOGI(TAG, "deinit uart%d", s_cfg.uart_port);
}
