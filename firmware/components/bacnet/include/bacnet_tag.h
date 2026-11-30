/*
 * bacnet_tag — BACnet APDU primitive encoding/decoding (ASHRAE 135 clause 20.2).
 * Pure C, host-testable. A focused subset: the application datatypes this
 * thermostat's objects expose, plus context open/close and context unsigned for
 * ReadProperty / ReadPropertyMultiple responses.
 */
#ifndef BACNET_TAG_H
#define BACNET_TAG_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Application tag numbers (clause 20.2.1.4). */
enum {
    BACNET_TAG_NULL = 0,
    BACNET_TAG_BOOLEAN = 1,
    BACNET_TAG_UNSIGNED_INT = 2,
    BACNET_TAG_SIGNED_INT = 3,
    BACNET_TAG_REAL = 4,
    BACNET_TAG_DOUBLE = 5,
    BACNET_TAG_OCTET_STRING = 6,
    BACNET_TAG_CHARACTER_STRING = 7,
    BACNET_TAG_BIT_STRING = 8,
    BACNET_TAG_ENUMERATED = 9,
    BACNET_TAG_DATE = 10,
    BACNET_TAG_TIME = 11,
    BACNET_TAG_OBJECT_ID = 12,
};

/* ---- application-tagged encoders (return bytes written) ------------------ */
int bacnet_encode_unsigned(uint8_t *buf, uint32_t value);
int bacnet_encode_enumerated(uint8_t *buf, uint32_t value);
int bacnet_encode_real(uint8_t *buf, float value);
int bacnet_encode_object_id(uint8_t *buf, uint16_t object_type, uint32_t instance);
int bacnet_encode_character_string(uint8_t *buf, size_t cap, const char *s);
/* BACnet Status_Flags: {in-alarm, fault, overridden, out-of-service}. */
int bacnet_encode_status_flags(uint8_t *buf, bool in_alarm, bool fault,
                               bool overridden, bool out_of_service);
int bacnet_encode_boolean(uint8_t *buf, bool value);
/* Generic bit string from packed octets (bit 0 = MSB of first octet). */
int bacnet_encode_bitstring(uint8_t *buf, const uint8_t *octets, int nbits);

/* ---- context-tagged helpers --------------------------------------------- */
int bacnet_encode_context_unsigned(uint8_t *buf, uint8_t tag_number, uint32_t value);
int bacnet_encode_opening_tag(uint8_t *buf, uint8_t tag_number);
int bacnet_encode_closing_tag(uint8_t *buf, uint8_t tag_number);

/* ---- decoders (return bytes consumed, or -1 on malformed) ---------------- */
/* Reads a tag octet (+ extended tag/length). For primitives, *len_value_type is
 * the value length; for an opening/closing context tag it is 0 (inspect the raw
 * caller distinguishes opening/closing by matching the raw tag octet). */
int bacnet_decode_tag(const uint8_t *buf, size_t len, uint8_t *tag_number,
                      bool *context, uint32_t *len_value_type);
int bacnet_decode_unsigned(const uint8_t *buf, size_t len, uint32_t lvt, uint32_t *value);
int bacnet_decode_enumerated(const uint8_t *buf, size_t len, uint32_t lvt, uint32_t *value);
int bacnet_decode_real(const uint8_t *buf, size_t len, float *value);
int bacnet_decode_object_id(const uint8_t *buf, size_t len,
                            uint16_t *object_type, uint32_t *instance);

#ifdef __cplusplus
}
#endif

#endif /* BACNET_TAG_H */
