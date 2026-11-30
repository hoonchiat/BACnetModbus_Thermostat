/*
 * rs485 — half-duplex RS-485 transport over a UART with direction (DE/RE) control.
 *
 * Owns one UART and the driver-enable GPIO, and performs the TX turnaround
 * (assert DE, send, wait for the last byte to shift out, release DE). Exactly
 * ONE protocol stack (Modbus RTU or BACnet MS/TP) binds to it at a time; the
 * fieldbus manager enforces that.
 *
 * This is the only hardware-bound surface of the fieldbus layer. The protocol
 * logic above it (register/present-value mapping) lives in the pure
 * `fieldbus_map` component and is host-tested.
 */
#ifndef RS485_H
#define RS485_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { RS485_PARITY_NONE = 0, RS485_PARITY_EVEN, RS485_PARITY_ODD } rs485_parity_t;

typedef struct {
    int             uart_port;    /* e.g. 1 (UART0 stays the console) */
    int             tx_gpio;
    int             rx_gpio;
    int             de_gpio;      /* DE/RE tied together; -1 if auto-direction xcvr */
    int             baud;         /* 9600..115200 */
    int             data_bits;    /* 8 */
    rs485_parity_t  parity;       /* N for BACnet MS/TP; N/E/O for Modbus */
    int             stop_bits;    /* 1 or 2 */
} rs485_config_t;

/* Configure the UART in RS-485 half-duplex mode and install the driver.
 * Returns 0 on success. TODO(impl): use uart_driver_install + uart_set_mode(
 * UART_MODE_RS485_HALF_DUPLEX) and either HW RTS as DE or a manual GPIO toggle. */
int  rs485_init(const rs485_config_t *cfg);

/* Blocking send with correct DE turnaround. Returns bytes written. */
int  rs485_write(const uint8_t *buf, size_t len);

/* Read up to len bytes, waiting at most timeout_ms. Returns bytes read. */
int  rs485_read(uint8_t *buf, size_t len, int timeout_ms);

/* Tear down the UART + DE GPIO (used when switching protocol/baud). */
void rs485_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* RS485_H */
