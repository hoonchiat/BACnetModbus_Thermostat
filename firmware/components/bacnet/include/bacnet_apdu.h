/*
 * bacnet_apdu — BACnet server APDU layer (ASHRAE 135, Protocol_Revision 23).
 *
 * Pure C, host-testable: given one received NPDU+APDU payload (an MS/TP data
 * frame body) it produces the response. Object access is injected via callbacks,
 * so the module has no device/state dependency and is tested with a mock;
 * firmware backs the callbacks with fieldbus_map + the object table.
 *
 * Services: Who-Is -> I-Am, ReadProperty, ReadPropertyMultiple, WriteProperty.
 * The Device object reports Protocol_Version 1 / Protocol_Revision 23 and the
 * required property set (incl. object-list and property-list); every object
 * carries its Rev-23 required properties (present-value, status-flags,
 * event-state, out-of-service, property-list, plus units / number-of-states /
 * polarity by type).
 */
#ifndef BACNET_APDU_H
#define BACNET_APDU_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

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
    /* number of application objects (excludes the Device object) */
    uint32_t (*count)(void);
    /* object-list element by index [0..count) */
    bool (*at)(uint32_t index, uint16_t *type, uint32_t *instance);
    /* metadata for (type,instance): Object_Name, Present_Value writability,
     * engineering Units (analog) and Number_Of_States (multistate). units =
     * 95 (no-units) and num_states = 0 when not applicable. */
    bool (*info)(uint16_t type, uint32_t instance, const char **name,
                 bool *writable, uint16_t *units, uint16_t *num_states);
    /* present value as a float (ordinal for multistate/binary); *valid drives
     * the Status_Flags fault bit. */
    float (*get)(uint16_t type, uint32_t instance, bool *valid);
    /* write Present_Value: 0 ok, 1 value-out-of-range, 2 write-access-denied. */
    int   (*set)(uint16_t type, uint32_t instance, float value);
} bacnet_object_io_t;

typedef struct {
    uint32_t    device_instance;
    const char *device_name;
    uint16_t    vendor_id;
    uint16_t    max_apdu;      /* e.g. 480 */
} bacnet_device_info_t;

/* Communication-control state carried across requests (owned by the caller).
 * comms_state: 0 enabled, 1 disabled, 2 disable-initiation. reinit_request is
 * set true when an accepted ReinitializeDevice asks for a (cold/warm) restart. */
enum { BACNET_COMMS_ENABLED = 0, BACNET_COMMS_DISABLED = 1, BACNET_COMMS_DISABLE_INITIATION = 2 };
typedef struct {
    int      comms_state;
    uint32_t comms_timer_s;   /* remaining disable time; 0 = indefinite */
    bool     reinit_request;
} bacnet_runtime_t;

/* Process one NPDU+APDU payload. Returns the response payload length written to
 * `out` (NPDU+APDU), or 0 when no response is warranted. */
int bacnet_apdu_process(const uint8_t *in, uint16_t in_len,
                        const bacnet_device_info_t *dev,
                        const bacnet_object_io_t *io,
                        bacnet_runtime_t *rt,
                        uint8_t *out, uint16_t out_cap);

#ifdef __cplusplus
}
#endif

#endif /* BACNET_APDU_H */
