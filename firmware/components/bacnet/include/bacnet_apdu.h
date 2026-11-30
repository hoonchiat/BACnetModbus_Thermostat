/*
 * bacnet_apdu — minimal BACnet server APDU layer (ASHRAE 135 clause 20/21).
 *
 * Pure C, host-testable: given one received NPDU+APDU payload (an MS/TP data
 * frame body), it produces the response payload. Object access is injected via
 * callbacks, so this module has no device/state dependency and is tested with a
 * mock; firmware backs the callbacks with fieldbus_map + the object table.
 *
 * Supported this increment: Who-Is -> I-Am, ReadProperty and WriteProperty of
 * Present_Value (plus ReadProperty of Object_Identifier / Object_Name /
 * Object_Type / Status_Flags). ReadPropertyMultiple, the full Device property
 * set, and DCC/RD are later increments.
 */
#ifndef BACNET_APDU_H
#define BACNET_APDU_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* BACnet object types used here. */
enum {
    BACNET_OBJ_ANALOG_INPUT = 0,
    BACNET_OBJ_ANALOG_VALUE = 2,
    BACNET_OBJ_BINARY_INPUT = 3,
    BACNET_OBJ_BINARY_VALUE = 5,
    BACNET_OBJ_DEVICE = 8,
    BACNET_OBJ_MULTISTATE_VALUE = 19,
};

/* Object access callbacks (implemented by the firmware over fieldbus_map). */
typedef struct {
    /* Is (type,instance) a known object? If so, *name = its Object_Name and
     * *writable = whether Present_Value accepts WriteProperty. */
    bool  (*info)(uint16_t type, uint32_t instance, const char **name, bool *writable);
    /* Present value as a float (REAL for analog; the ordinal for multistate/binary).
     * *valid = false marks an unreliable reading (drives Status_Flags fault). */
    float (*get)(uint16_t type, uint32_t instance, bool *valid);
    /* Write Present_Value. Returns: 0 ok, 1 value-out-of-range, 2 write-access-denied. */
    int   (*set)(uint16_t type, uint32_t instance, float value);
} bacnet_object_io_t;

typedef struct {
    uint32_t    device_instance;
    const char *device_name;
    uint16_t    vendor_id;
    uint16_t    max_apdu;      /* e.g. 480 */
} bacnet_device_info_t;

/* Process one NPDU+APDU payload. Returns the response payload length written to
 * `out` (NPDU+APDU), or 0 when no response is warranted. */
int bacnet_apdu_process(const uint8_t *in, uint16_t in_len,
                        const bacnet_device_info_t *dev,
                        const bacnet_object_io_t *io,
                        uint8_t *out, uint16_t out_cap);

#ifdef __cplusplus
}
#endif

#endif /* BACNET_APDU_H */
