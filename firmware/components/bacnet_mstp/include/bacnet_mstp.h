/*
 * bacnet_mstp — BACnet MS/TP server (Master node) over RS-485.
 *
 * Built from scratch on the in-house, host-tested `bacnet` core (MS/TP CRCs,
 * frame codec, APDU tag codec) + the `rs485` transport — no third-party stack,
 * so the whole tree stays Apache-2.0. The device answers Who-Is/ReadProperty/
 * ReadPropertyMultiple/WriteProperty for the object list in docs/BACNET.md;
 * Present_Value get/set is delegated to the pure, host-tested `fieldbus_map`.
 */
#ifndef BACNET_MSTP_H
#define BACNET_MSTP_H

#include <stdint.h>
#include "rs485.h"
#include "fieldbus_map.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t device_id;      /* BACnet Device object instance (0..4194302) */
    uint8_t  mac;            /* MS/TP MAC address 0..127 (master range)    */
    uint8_t  max_master;     /* Max_Master (default 127)                   */
    uint8_t  max_info_frames;/* default 1                                  */
    int      uart_port;
    int      tx_gpio, rx_gpio, de_gpio;
    int      baud;           /* MS/TP is always 8N1                         */
} bacnet_mstp_config_t;

typedef struct {
    void (*snapshot)(fb_point_t *out);          /* fill a read snapshot      */
    void (*apply)(const fb_point_t *written);    /* commit an accepted write  */
} bacnet_mstp_hooks_t;

/* Bring up the RS-485 transport + MS/TP task. Returns 0 on success. */
int  bacnet_mstp_start(const bacnet_mstp_config_t *cfg, const bacnet_mstp_hooks_t *hooks);

/* Stop + release (used on protocol/baud change before reboot). */
void bacnet_mstp_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* BACNET_MSTP_H */
