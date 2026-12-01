/*
 * bacnet_apdu.c — BACnet server request handler (Protocol_Revision 23).
 * Who-Is / ReadProperty / ReadPropertyMultiple / WriteProperty. Pure; builds on
 * bacnet_tag. See bacnet_apdu.h.
 */
#include "bacnet_apdu.h"
#include "bacnet_tag.h"
#include <string.h>

/* Conformance signalling. */
#define PROTOCOL_VERSION   1
#define PROTOCOL_REVISION  23
#define MODEL_NAME         "BACnet-Modbus-Thermostat"
#define VENDOR_NAME        "DIY Open BAS"
#define FIRMWARE_REVISION  "1.0"
#define APP_SW_VERSION     "1.0"

/* PDU types (high nibble of first APDU octet). */
#define PDU_CONFIRMED   0x00
#define PDU_UNCONFIRMED 0x10
#define PDU_SIMPLE_ACK  0x20
#define PDU_COMPLEX_ACK 0x30
#define PDU_ERROR       0x50
#define PDU_REJECT      0x60

/* Services. */
#define SVC_I_AM             0
#define SVC_WHO_IS           8
#define SVC_READ_PROPERTY    12
#define SVC_READ_PROP_MULT   14
#define SVC_WRITE_PROPERTY   15
#define SVC_DCC              17   /* DeviceCommunicationControl */
#define SVC_RD               20   /* ReinitializeDevice         */

/* Property identifiers (clause 21). */
#define PROP_APP_SW_VERSION   12
#define PROP_EVENT_STATE      36
#define PROP_FIRMWARE_REV     44
#define PROP_MAX_APDU         62
#define PROP_MODEL_NAME       70
#define PROP_NUMBER_OF_STATES 74
#define PROP_OBJECT_ID        75
#define PROP_OBJECT_LIST      76
#define PROP_OBJECT_NAME      77
#define PROP_OBJECT_TYPE      79
#define PROP_OUT_OF_SERVICE   81
#define PROP_POLARITY         84
#define PROP_PRESENT_VALUE    85
#define PROP_PROTO_OBJ_TYPES  96
#define PROP_PROTO_SERVICES   97
#define PROP_PROTOCOL_VERSION 98
#define PROP_SEGMENTATION     107
#define PROP_STATUS_FLAGS     111
#define PROP_SYSTEM_STATUS    112
#define PROP_UNITS            117
#define PROP_VENDOR_NAME      121
#define PROP_VENDOR_ID        120
#define PROP_APDU_TIMEOUT     11
#define PROP_APDU_RETRIES     73
#define PROP_DATABASE_REV     155
#define PROP_PROTOCOL_REV     139
#define PROP_PROPERTY_LIST    371

#define UNITS_NO_UNITS 95

/* Error classes / codes, reject reason. */
#define ECLASS_OBJECT   1
#define ECLASS_PROPERTY 2
#define ECODE_UNKNOWN_OBJECT      31
#define ECODE_UNKNOWN_PROPERTY    32
#define ECODE_VALUE_OUT_OF_RANGE  37
#define ECODE_WRITE_ACCESS_DENIED 40
#define ECODE_INVALID_ARRAY_INDEX 42
#define REJECT_UNRECOGNIZED_SERVICE 9
#define ECLASS_DEVICE   0
#define ECLASS_SERVICES 5
#define ECODE_OTHER 0
#define ECODE_OPT_NOT_SUPPORTED 45

#define SEGMENTATION_NONE 3
#define OPENING_TAG(n) (uint8_t)(((n) << 4) | 0x0E)
#define CLOSING_TAG(n) (uint8_t)(((n) << 4) | 0x0F)

/* encode_object_property return codes (<0). */
#define EP_UNKNOWN_PROPERTY (-1)
#define EP_INVALID_INDEX    (-2)

static int put_npdu(uint8_t *out) { out[0] = 0x01; out[1] = 0x00; return 2; }

static int put_context_object_id(uint8_t *b, uint8_t tag, uint16_t type, uint32_t inst)
{
    b[0] = (uint8_t)((tag << 4) | 0x08 | 0x04);
    uint32_t v = (((uint32_t)type & 0x3FF) << 22) | (inst & 0x3FFFFF);
    b[1] = (uint8_t)(v >> 24); b[2] = (uint8_t)(v >> 16);
    b[3] = (uint8_t)(v >> 8);  b[4] = (uint8_t)v;
    return 5;
}

static int error_pdu(uint8_t *out, uint8_t svc, uint8_t invoke, uint32_t ec, uint32_t co)
{
    int n = put_npdu(out);
    out[n++] = PDU_ERROR; out[n++] = invoke; out[n++] = svc;
    n += bacnet_encode_enumerated(out + n, ec);
    n += bacnet_encode_enumerated(out + n, co);
    return n;
}

static int npdu_apdu_offset(const uint8_t *in, uint16_t len)
{
    if (len < 2 || in[0] != 0x01) return -1;
    uint8_t ctrl = in[1];
    int off = 2;
    if (ctrl & 0x20) { if (off + 3 > len) return -1; off += 3 + in[off + 2]; }
    if (ctrl & 0x08) { if (off + 3 > len) return -1; off += 3 + in[off + 2]; }
    if (ctrl & 0x20) off += 1;
    return (off < len) ? off : -1;
}

static void set_bit(uint8_t *octets, int idx) { octets[idx / 8] |= (uint8_t)(0x80 >> (idx % 8)); }

/* property-list contents (excludes object-id/name/type and property-list). */
static int property_list_ids(uint16_t otype, bool is_device, uint32_t *ids)
{
    if (is_device) {
        static const uint32_t L[] = {
            PROP_SYSTEM_STATUS, PROP_VENDOR_NAME, PROP_VENDOR_ID, PROP_MODEL_NAME,
            PROP_FIRMWARE_REV, PROP_APP_SW_VERSION, PROP_PROTOCOL_VERSION, PROP_PROTOCOL_REV,
            PROP_PROTO_SERVICES, PROP_PROTO_OBJ_TYPES, PROP_OBJECT_LIST, PROP_MAX_APDU,
            PROP_SEGMENTATION, PROP_APDU_TIMEOUT, PROP_APDU_RETRIES, PROP_DATABASE_REV };
        memcpy(ids, L, sizeof L); return (int)(sizeof L / sizeof L[0]);
    }
    uint32_t last = (otype == BACNET_OBJ_MULTISTATE_VALUE) ? PROP_NUMBER_OF_STATES
                  : (otype == BACNET_OBJ_BINARY_INPUT || otype == BACNET_OBJ_BINARY_VALUE)
                    ? PROP_POLARITY : PROP_UNITS;
    uint32_t L[] = { PROP_PRESENT_VALUE, PROP_STATUS_FLAGS, PROP_EVENT_STATE,
                     PROP_OUT_OF_SERVICE, last };
    memcpy(ids, L, sizeof L); return 5;
}

/* Encode an array property element-or-whole per the (optional) array index. */
static int encode_array(uint8_t *v, const uint32_t *elems, int n, int is_objid,
                        int32_t idx)
{
    if (idx == 0) return bacnet_encode_unsigned(v, (uint32_t)n);     /* element count */
    if (idx > 0) {
        if (idx > n) return EP_INVALID_INDEX;
        return is_objid
            ? bacnet_encode_object_id(v, (uint16_t)(elems[idx - 1] >> 22),
                                      elems[idx - 1] & 0x3FFFFF)
            : bacnet_encode_enumerated(v, elems[idx - 1]);
    }
    int b = 0;
    for (int i = 0; i < n; ++i)
        b += is_objid
            ? bacnet_encode_object_id(v + b, (uint16_t)(elems[i] >> 22), elems[i] & 0x3FFFFF)
            : bacnet_encode_enumerated(v + b, elems[i]);
    return b;
}

/* Build a property value into v[] (the content between the [3] opening/closing
 * tags of a ReadProperty-ACK). Returns bytes, or EP_* (<0). */
static int encode_object_property(uint8_t *v, uint16_t otype, uint32_t oinst,
                                  uint32_t propid, int32_t arrayidx, bool is_device,
                                  const bacnet_device_info_t *dev,
                                  const bacnet_object_io_t *io)
{
    if (is_device) {
        switch (propid) {
        case PROP_OBJECT_ID:       return bacnet_encode_object_id(v, BACNET_OBJ_DEVICE, dev->device_instance);
        case PROP_OBJECT_TYPE:     return bacnet_encode_enumerated(v, BACNET_OBJ_DEVICE);
        case PROP_OBJECT_NAME:     return bacnet_encode_character_string(v, 128, dev->device_name ? dev->device_name : "");
        case PROP_SYSTEM_STATUS:   return bacnet_encode_enumerated(v, 0 /* operational */);
        case PROP_VENDOR_NAME:     return bacnet_encode_character_string(v, 64, VENDOR_NAME);
        case PROP_VENDOR_ID:       return bacnet_encode_unsigned(v, dev->vendor_id);
        case PROP_MODEL_NAME:      return bacnet_encode_character_string(v, 64, MODEL_NAME);
        case PROP_FIRMWARE_REV:    return bacnet_encode_character_string(v, 32, FIRMWARE_REVISION);
        case PROP_APP_SW_VERSION:  return bacnet_encode_character_string(v, 32, APP_SW_VERSION);
        case PROP_PROTOCOL_VERSION:return bacnet_encode_unsigned(v, PROTOCOL_VERSION);
        case PROP_PROTOCOL_REV:    return bacnet_encode_unsigned(v, PROTOCOL_REVISION);
        case PROP_MAX_APDU:        return bacnet_encode_unsigned(v, dev->max_apdu);
        case PROP_SEGMENTATION:    return bacnet_encode_enumerated(v, SEGMENTATION_NONE);
        case PROP_DATABASE_REV:    return bacnet_encode_unsigned(v, 1);
        case PROP_APDU_TIMEOUT:    return bacnet_encode_unsigned(v, 3000);
        case PROP_APDU_RETRIES:    return bacnet_encode_unsigned(v, 3);
        case PROP_PROTO_SERVICES: {
            uint8_t b[5] = {0};        /* 40-bit BACnetServicesSupported */
            set_bit(b, 12); set_bit(b, 14); set_bit(b, 15); set_bit(b, 17);
            set_bit(b, 20); set_bit(b, 26); set_bit(b, 34);
            return bacnet_encode_bitstring(v, b, 40);
        }
        case PROP_PROTO_OBJ_TYPES: {
            uint8_t b[3] = {0};        /* object types supported */
            set_bit(b, 0); set_bit(b, 2); set_bit(b, 3); set_bit(b, 5); set_bit(b, 8); set_bit(b, 19);
            return bacnet_encode_bitstring(v, b, 20);
        }
        case PROP_OBJECT_LIST: {
            uint32_t elems[32]; int n = 0;
            elems[n++] = ((uint32_t)BACNET_OBJ_DEVICE << 22) | (dev->device_instance & 0x3FFFFF);
            uint32_t cnt = io->count();
            for (uint32_t k = 0; k < cnt && n < 32; ++k) {
                uint16_t t; uint32_t i2;
                if (io->at(k, &t, &i2)) elems[n++] = ((uint32_t)t << 22) | (i2 & 0x3FFFFF);
            }
            return encode_array(v, elems, n, 1 /*objid*/, arrayidx);
        }
        case PROP_PROPERTY_LIST: {
            uint32_t ids[24]; int n = property_list_ids(0, true, ids);
            return encode_array(v, ids, n, 0 /*enumerated*/, arrayidx);
        }
        default: return EP_UNKNOWN_PROPERTY;
        }
    }

    /* non-device object */
    const char *name = NULL; bool w; uint16_t units = UNITS_NO_UNITS, num_states = 0;
    io->info(otype, oinst, &name, &w, &units, &num_states);
    switch (propid) {
    case PROP_OBJECT_ID:   return bacnet_encode_object_id(v, otype, oinst);
    case PROP_OBJECT_TYPE: return bacnet_encode_enumerated(v, otype);
    case PROP_OBJECT_NAME: return bacnet_encode_character_string(v, 64, name ? name : "");
    case PROP_EVENT_STATE: return bacnet_encode_enumerated(v, 0 /* normal */);
    case PROP_OUT_OF_SERVICE: return bacnet_encode_boolean(v, false);
    case PROP_STATUS_FLAGS: {
        bool valid = true; io->get(otype, oinst, &valid);
        return bacnet_encode_status_flags(v, false, !valid, false, false);
    }
    case PROP_PRESENT_VALUE: {
        bool valid; float val = io->get(otype, oinst, &valid);
        if (otype == BACNET_OBJ_ANALOG_INPUT || otype == BACNET_OBJ_ANALOG_VALUE)
            return bacnet_encode_real(v, val);
        if (otype == BACNET_OBJ_MULTISTATE_VALUE)
            return bacnet_encode_unsigned(v, (uint32_t)(val + 0.5f));
        return bacnet_encode_enumerated(v, (uint32_t)(val + 0.5f));   /* binary */
    }
    case PROP_UNITS:
        if (otype != BACNET_OBJ_ANALOG_INPUT && otype != BACNET_OBJ_ANALOG_VALUE)
            return EP_UNKNOWN_PROPERTY;
        return bacnet_encode_enumerated(v, units);
    case PROP_NUMBER_OF_STATES:
        if (otype != BACNET_OBJ_MULTISTATE_VALUE) return EP_UNKNOWN_PROPERTY;
        return bacnet_encode_unsigned(v, num_states);
    case PROP_POLARITY:
        if (otype != BACNET_OBJ_BINARY_INPUT && otype != BACNET_OBJ_BINARY_VALUE)
            return EP_UNKNOWN_PROPERTY;
        return bacnet_encode_enumerated(v, 0 /* normal */);
    case PROP_PROPERTY_LIST: {
        uint32_t ids[24]; int n = property_list_ids(otype, false, ids);
        return encode_array(v, ids, n, 0, arrayidx);
    }
    default: return EP_UNKNOWN_PROPERTY;
    }
}

/* Parse ctx[0] object-id + ctx[1] property-id + optional ctx[2] array index.
 * Returns bytes consumed, or -1. */
static int parse_object_and_property(const uint8_t *p, int rem, uint16_t *otype,
                                     uint32_t *oinst, uint32_t *propid, int32_t *arrayidx)
{
    uint8_t tn; bool ctx; uint32_t lvt; const uint8_t *p0 = p;
    int c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
    if (c <= 0 || !ctx || tn != 0 || lvt != 4) return -1;
    if (bacnet_decode_object_id(p + c, rem - c, otype, oinst) < 0) return -1;
    p += c + 4; rem -= c + 4;

    c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
    if (c <= 0 || !ctx || tn != 1) return -1;
    if (bacnet_decode_unsigned(p + c, rem - c, lvt, propid) < 0) return -1;
    p += c + lvt; rem -= c + lvt;

    *arrayidx = -1;
    if (rem > 0) {
        c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
        if (c > 0 && ctx && tn == 2) {
            uint32_t ai; if (bacnet_decode_unsigned(p + c, rem - c, lvt, &ai) >= 0) {
                *arrayidx = (int32_t)ai; p += c + lvt;
            }
        }
    }
    return (int)(p - p0);
}

static int handle_read_property(const uint8_t *p, int rem, uint8_t invoke,
                                const bacnet_device_info_t *dev,
                                const bacnet_object_io_t *io, uint8_t *out, uint16_t out_cap)
{
    uint16_t otype; uint32_t oinst, propid; int32_t arrayidx;
    if (parse_object_and_property(p, rem, &otype, &oinst, &propid, &arrayidx) < 0) return 0;

    bool is_device = (otype == BACNET_OBJ_DEVICE && oinst == dev->device_instance);
    const char *nm; bool w; uint16_t u, ns;
    if (!is_device && !io->info(otype, oinst, &nm, &w, &u, &ns))
        return error_pdu(out, SVC_READ_PROPERTY, invoke, ECLASS_OBJECT, ECODE_UNKNOWN_OBJECT);

    uint8_t v[256];
    int vn = encode_object_property(v, otype, oinst, propid, arrayidx, is_device, dev, io);
    if (vn == EP_UNKNOWN_PROPERTY)
        return error_pdu(out, SVC_READ_PROPERTY, invoke, ECLASS_PROPERTY, ECODE_UNKNOWN_PROPERTY);
    if (vn == EP_INVALID_INDEX)
        return error_pdu(out, SVC_READ_PROPERTY, invoke, ECLASS_PROPERTY, ECODE_INVALID_ARRAY_INDEX);

    int n = put_npdu(out);
    out[n++] = PDU_COMPLEX_ACK; out[n++] = invoke; out[n++] = SVC_READ_PROPERTY;
    n += put_context_object_id(out + n, 0, otype, oinst);
    n += bacnet_encode_context_unsigned(out + n, 1, propid);
    if (arrayidx >= 0) n += bacnet_encode_context_unsigned(out + n, 2, (uint32_t)arrayidx);
    n += bacnet_encode_opening_tag(out + n, 3);
    if ((uint16_t)(n + vn + 1) > out_cap) return 0;
    memcpy(out + n, v, vn); n += vn;
    n += bacnet_encode_closing_tag(out + n, 3);
    return n;
}

static int handle_read_property_multiple(const uint8_t *p, int rem, uint8_t invoke,
                                         const bacnet_device_info_t *dev,
                                         const bacnet_object_io_t *io,
                                         uint8_t *out, uint16_t out_cap)
{
    int n = put_npdu(out);
    out[n++] = PDU_COMPLEX_ACK; out[n++] = invoke; out[n++] = SVC_READ_PROP_MULT;

    uint8_t tn; bool ctx; uint32_t lvt;
    while (rem > 0) {
        /* read-access-spec: [0] object-id, [1] list of property references */
        int c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
        if (c <= 0 || !ctx || tn != 0 || lvt != 4) return 0;
        uint16_t otype; uint32_t oinst;
        if (bacnet_decode_object_id(p + c, rem - c, &otype, &oinst) < 0) return 0;
        p += c + 4; rem -= c + 4;
        if (rem < 1 || p[0] != OPENING_TAG(1)) return 0;
        p += 1; rem -= 1;

        bool is_device = (otype == BACNET_OBJ_DEVICE && oinst == dev->device_instance);
        const char *nm; bool w; uint16_t u, ns;
        bool known = is_device || io->info(otype, oinst, &nm, &w, &u, &ns);

        n += put_context_object_id(out + n, 0, otype, oinst);
        n += bacnet_encode_opening_tag(out + n, 1);          /* list of results */

        while (rem >= 1 && p[0] != CLOSING_TAG(1)) {
            uint32_t propid; int32_t arrayidx = -1;
            c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);  /* [0] property-id */
            if (c <= 0 || !ctx || tn != 0) return 0;
            if (bacnet_decode_unsigned(p + c, rem - c, lvt, &propid) < 0) return 0;
            p += c + lvt; rem -= c + lvt;
            if (rem >= 1) {                                  /* optional [1] array index */
                int c2 = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
                if (c2 > 0 && ctx && tn == 1) {
                    uint32_t ai; if (bacnet_decode_unsigned(p + c2, rem - c2, lvt, &ai) >= 0) {
                        arrayidx = (int32_t)ai; p += c2 + lvt; rem -= c2 + lvt;
                    }
                }
            }
            n += bacnet_encode_context_unsigned(out + n, 2, propid);
            if (arrayidx >= 0) n += bacnet_encode_context_unsigned(out + n, 3, (uint32_t)arrayidx);

            uint8_t v[256]; int vn = known
                ? encode_object_property(v, otype, oinst, propid, arrayidx, is_device, dev, io)
                : EP_UNKNOWN_PROPERTY;
            if (vn >= 0) {
                n += bacnet_encode_opening_tag(out + n, 4);  /* property-value */
                if ((uint16_t)(n + vn + 8) > out_cap) return 0;
                memcpy(out + n, v, vn); n += vn;
                n += bacnet_encode_closing_tag(out + n, 4);
            } else {                                         /* property-access-error */
                uint32_t ec = known ? ECLASS_PROPERTY : ECLASS_OBJECT;
                uint32_t co = !known ? ECODE_UNKNOWN_OBJECT
                             : (vn == EP_INVALID_INDEX ? ECODE_INVALID_ARRAY_INDEX
                                                       : ECODE_UNKNOWN_PROPERTY);
                n += bacnet_encode_opening_tag(out + n, 5);
                n += bacnet_encode_enumerated(out + n, ec);
                n += bacnet_encode_enumerated(out + n, co);
                n += bacnet_encode_closing_tag(out + n, 5);
            }
        }
        if (rem < 1) return 0;
        p += 1; rem -= 1;                                    /* consume CLOSING_TAG(1) */
        n += bacnet_encode_closing_tag(out + n, 1);
    }
    return n;
}

static int handle_write_property(const uint8_t *p, int rem, uint8_t invoke,
                                 const bacnet_object_io_t *io, uint8_t *out)
{
    uint16_t otype; uint32_t oinst, propid; int32_t arrayidx;
    int consumed = parse_object_and_property(p, rem, &otype, &oinst, &propid, &arrayidx);
    if (consumed < 0) return 0;
    p += consumed; rem -= consumed;

    if (rem < 1 || p[0] != OPENING_TAG(3)) return 0;
    p += 1; rem -= 1;

    uint8_t tn; bool ctx; uint32_t lvt; float value;
    int c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
    if (c <= 0 || ctx) return 0;
    if (tn == BACNET_TAG_REAL) {
        if (bacnet_decode_real(p + c, rem - c, &value) < 0) return 0;
    } else if (tn == BACNET_TAG_UNSIGNED_INT || tn == BACNET_TAG_ENUMERATED) {
        uint32_t uu; if (bacnet_decode_unsigned(p + c, rem - c, lvt, &uu) < 0) return 0;
        value = (float)uu;
    } else {
        return error_pdu(out, SVC_WRITE_PROPERTY, invoke, ECLASS_PROPERTY, ECODE_VALUE_OUT_OF_RANGE);
    }

    if (propid != PROP_PRESENT_VALUE)
        return error_pdu(out, SVC_WRITE_PROPERTY, invoke, ECLASS_PROPERTY, ECODE_WRITE_ACCESS_DENIED);

    const char *nm; bool writable = false; uint16_t u, ns;
    if (!io->info(otype, oinst, &nm, &writable, &u, &ns))
        return error_pdu(out, SVC_WRITE_PROPERTY, invoke, ECLASS_OBJECT, ECODE_UNKNOWN_OBJECT);
    if (!writable)
        return error_pdu(out, SVC_WRITE_PROPERTY, invoke, ECLASS_PROPERTY, ECODE_WRITE_ACCESS_DENIED);

    int r = io->set(otype, oinst, value);
    if (r == 1) return error_pdu(out, SVC_WRITE_PROPERTY, invoke, ECLASS_PROPERTY, ECODE_VALUE_OUT_OF_RANGE);
    if (r == 2) return error_pdu(out, SVC_WRITE_PROPERTY, invoke, ECLASS_PROPERTY, ECODE_WRITE_ACCESS_DENIED);

    int n = put_npdu(out);
    out[n++] = PDU_SIMPLE_ACK; out[n++] = invoke; out[n++] = SVC_WRITE_PROPERTY;
    return n;
}

static int handle_dcc(const uint8_t *p, int rem, uint8_t invoke,
                      bacnet_runtime_t *rt, uint8_t *out)
{
    uint32_t duration = 0; int32_t endis = -1;
    while (rem > 0) {
        uint8_t tn; bool ctx; uint32_t lvt;
        int c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
        if (c <= 0 || !ctx) break;
        if (tn == 0) { bacnet_decode_unsigned(p + c, rem - c, lvt, &duration); }
        else if (tn == 1) { uint32_t e = 0; bacnet_decode_unsigned(p + c, rem - c, lvt, &e); endis = (int32_t)e; }
        /* tn == 2 (password) accepted without a configured password */
        p += c + lvt; rem -= c + lvt;
    }
    if (endis < 0 || endis > 2)
        return error_pdu(out, SVC_DCC, invoke, ECLASS_SERVICES, ECODE_OTHER);
    if (rt) { rt->comms_state = (int)endis; rt->comms_timer_s = duration * 60; }
    int n = put_npdu(out);
    out[n++] = PDU_SIMPLE_ACK; out[n++] = invoke; out[n++] = SVC_DCC;
    return n;
}

static int handle_rd(const uint8_t *p, int rem, uint8_t invoke,
                     bacnet_runtime_t *rt, uint8_t *out)
{
    uint8_t tn; bool ctx; uint32_t lvt, state = 0xFFFF;
    int c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
    if (c > 0 && ctx && tn == 0) bacnet_decode_unsigned(p + c, rem - c, lvt, &state);
    if (state == 0 || state == 1) {   /* coldstart / warmstart */
        if (rt) rt->reinit_request = true;
        int n = put_npdu(out);
        out[n++] = PDU_SIMPLE_ACK; out[n++] = invoke; out[n++] = SVC_RD;
        return n;
    }
    return error_pdu(out, SVC_RD, invoke, ECLASS_DEVICE, ECODE_OPT_NOT_SUPPORTED);
}

int bacnet_apdu_process(const uint8_t *in, uint16_t in_len,
                        const bacnet_device_info_t *dev,
                        const bacnet_object_io_t *io,
                        bacnet_runtime_t *rt,
                        uint8_t *out, uint16_t out_cap)
{
    int off = npdu_apdu_offset(in, in_len);
    if (off < 0) return 0;
    const uint8_t *ap = in + off;
    int aplen = in_len - off;
    if (aplen < 2) return 0;
    uint8_t pdu = (uint8_t)(ap[0] & 0xF0);
    int comms = rt ? rt->comms_state : BACNET_COMMS_ENABLED;

    if (pdu == PDU_UNCONFIRMED) {
        if (ap[1] != SVC_WHO_IS) return 0;
        if (comms != BACNET_COMMS_ENABLED) return 0;  /* I-Am is initiation */
        const uint8_t *p = ap + 2; int rem = aplen - 2;
        if (rem > 0) {                      /* optional device-instance range */
            uint8_t tn; bool ctx; uint32_t lvt, lo = 0, hi = 0;
            int c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
            if (c > 0 && ctx && tn == 0 && bacnet_decode_unsigned(p + c, rem - c, lvt, &lo) >= 0) {
                p += c + lvt; rem -= c + lvt;
                c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
                if (c > 0 && ctx && tn == 1 && bacnet_decode_unsigned(p + c, rem - c, lvt, &hi) >= 0)
                    if (dev->device_instance < lo || dev->device_instance > hi) return 0;
            }
        }
        int n = put_npdu(out);
        out[n++] = PDU_UNCONFIRMED; out[n++] = SVC_I_AM;
        n += bacnet_encode_object_id(out + n, BACNET_OBJ_DEVICE, dev->device_instance);
        n += bacnet_encode_unsigned(out + n, dev->max_apdu);
        n += bacnet_encode_enumerated(out + n, SEGMENTATION_NONE);
        n += bacnet_encode_unsigned(out + n, dev->vendor_id);
        return n;
    }

    if (pdu == PDU_CONFIRMED) {
        if (aplen < 4) return 0;
        uint8_t invoke = ap[2], svc = ap[3];
        const uint8_t *p = ap + 4; int rem = aplen - 4;
        if (comms == BACNET_COMMS_DISABLED && svc != SVC_DCC && svc != SVC_RD)
            return 0;   /* communication disabled: answer only DCC / RD */
        if (svc == SVC_DCC) return handle_dcc(p, rem, invoke, rt, out);
        if (svc == SVC_RD)  return handle_rd(p, rem, invoke, rt, out);
        if (svc == SVC_READ_PROPERTY)
            return handle_read_property(p, rem, invoke, dev, io, out, out_cap);
        if (svc == SVC_READ_PROP_MULT)
            return handle_read_property_multiple(p, rem, invoke, dev, io, out, out_cap);
        if (svc == SVC_WRITE_PROPERTY)
            return handle_write_property(p, rem, invoke, io, out);
        int n = put_npdu(out);
        out[n++] = PDU_REJECT; out[n++] = invoke; out[n++] = REJECT_UNRECOGNIZED_SERVICE;
        return n;
    }
    return 0;
}
