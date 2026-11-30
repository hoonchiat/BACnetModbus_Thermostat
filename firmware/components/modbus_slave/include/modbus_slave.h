/*
 * modbus_slave — Modbus RTU slave (server) over RS-485.
 *
 * Thin wrapper over the `espressif/esp-modbus` managed component (FreeMODBUS)
 * in RTU slave mode. The register map itself (addresses, scaling, clamps) is
 * the pure, host-tested `fieldbus_map` component; this layer just binds
 * esp-modbus's register areas to it and pumps the state in/out each poll.
 *
 * Register map: docs/MODBUS.md.
 */
#ifndef MODBUS_SLAVE_H
#define MODBUS_SLAVE_H

#include <stdint.h>
#include "rs485.h"
#include "fieldbus_map.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t         slave_addr;   /* 1..247 */
    int             uart_port;
    int             tx_gpio, rx_gpio, de_gpio;
    int             baud;
    rs485_parity_t  parity;
    int             stop_bits;
} modbus_slave_config_t;

/* Callbacks the slave uses to read/apply live state (implemented by app_fieldbus,
 * backed by g_state under the app lock). */
typedef struct {
    void (*snapshot)(fb_point_t *out);          /* fill a read snapshot      */
    void (*apply)(const fb_point_t *written);    /* commit an accepted write  */
} modbus_slave_hooks_t;

/* Start the RTU slave task. Returns 0 on success. */
int  modbus_slave_start(const modbus_slave_config_t *cfg, const modbus_slave_hooks_t *hooks);

/* Stop + release (used on protocol/baud change before reboot). */
void modbus_slave_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* MODBUS_SLAVE_H */
