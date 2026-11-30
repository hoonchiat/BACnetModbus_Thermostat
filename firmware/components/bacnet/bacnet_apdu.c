/*
 * bacnet_apdu.c — minimal BACnet server request handler (Who-Is / ReadProperty /
 * WriteProperty). Pure; builds on bacnet_tag. See bacnet_apdu.h.
 */
#include "bacnet_apdu.h"
#include "bacnet_tag.h"

/* PDU types (high nibble of the first APDU octet). */
#define PDU_CONFIRMED   0x00
#define PDU_UNCONFIRMED 0x10
#define PDU_SIMPLE_ACK  0x20
#define PDU_COMPLEX_ACK 0x30
#define PDU_ERROR       0x50
#define PDU_REJECT      0x60

/* Service choices. */
#define SVC_I_AM           0
#define SVC_WHO_IS         8
#define SVC_READ_PROPERTY  12
#define SVC_WRITE_PROPERTY 15

/* Property identifiers. */
#define PROP_OBJECT_IDENTIFIER 75
#define PROP_OBJECT_NAME       77
#define PROP_OBJECT_TYPE       79
#define PROP_PRESENT_VALUE     85
#define PROP_STATUS_FLAGS      111

/* Error classes / codes, reject reason. */
#define ECLASS_OBJECT   1
#define ECLASS_PROPERTY 2
#define ECODE_UNKNOWN_OBJECT     31
#define ECODE_UNKNOWN_PROPERTY   32
#define ECODE_VALUE_OUT_OF_RANGE 37
#define ECODE_WRITE_ACCESS_DENIED 40
#define REJECT_UNRECOGNIZED_SERVICE 9

#define SEGMENTATION_NONE 3
#define OPENING_TAG_3 0x3E
#define CLOSING_TAG_3 0x3F

static int put_npdu(uint8_t *out)
{
    out[0] = 0x01;   /* version 1 */
    out[1] = 0x00;   /* control: no routing, not a network message */
    return 2;
}

static int put_context_object_id(uint8_t *b, uint8_t tag, uint16_t type, uint32_t inst)
{
    b[0] = (uint8_t)((tag << 4) | 0x08 | 0x04);   /* context tag, length 4 */
    uint32_t v = (((uint32_t)type & 0x3FF) << 22) | (inst & 0x3FFFFF);
    b[1] = (uint8_t)(v >> 24); b[2] = (uint8_t)(v >> 16);
    b[3] = (uint8_t)(v >> 8);  b[4] = (uint8_t)v;
    return 5;
}

static int error_pdu(uint8_t *out, uint8_t invoke, uint8_t svc,
                     uint32_t eclass, uint32_t ecode)
{
    int n = put_npdu(out);
    out[n++] = PDU_ERROR;
    out[n++] = invoke;
    out[n++] = svc;
    n += bacnet_encode_enumerated(out + n, eclass);
    n += bacnet_encode_enumerated(out + n, ecode);
    return n;
}

/* Skip the NPDU header; returns the APDU offset or -1. */
static int npdu_apdu_offset(const uint8_t *in, uint16_t len)
{
    if (len < 2 || in[0] != 0x01) return -1;
    uint8_t ctrl = in[1];
    int off = 2;
    if (ctrl & 0x20) {                       /* destination present */
        if (off + 3 > len) return -1;
        off += 3 + in[off + 2];              /* DNET(2)+DLEN(1)+DADR(DLEN) */
    }
    if (ctrl & 0x08) {                       /* source present */
        if (off + 3 > len) return -1;
        off += 3 + in[off + 2];
    }
    if (ctrl & 0x20) off += 1;               /* hop count (with dest) */
    return (off < len) ? off : -1;
}

/* Build a Present_Value application value for an object. Returns bytes, -1 if
 * the object type has no Present_Value. */
static int encode_present_value(uint8_t *b, const bacnet_object_io_t *io,
                                uint16_t type, uint32_t inst)
{
    bool valid;
    float v = io->get(type, inst, &valid);
    if (type == BACNET_OBJ_ANALOG_INPUT || type == BACNET_OBJ_ANALOG_VALUE)
        return bacnet_encode_real(b, v);
    if (type == BACNET_OBJ_MULTISTATE_VALUE)
        return bacnet_encode_unsigned(b, (uint32_t)(v + 0.5f));
    if (type == BACNET_OBJ_BINARY_INPUT || type == BACNET_OBJ_BINARY_VALUE)
        return bacnet_encode_enumerated(b, (uint32_t)(v + 0.5f));
    return -1;
}

static int handle_read_property(const uint8_t *p, int rem, uint8_t invoke,
                                const bacnet_device_info_t *dev,
                                const bacnet_object_io_t *io,
                                uint8_t *out, uint16_t out_cap)
{
    uint8_t tn; bool ctx; uint32_t lvt;
    uint16_t otype; uint32_t oinst, propid = 0;

    int c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
    if (c <= 0 || !ctx || tn != 0 || lvt != 4) return 0;
    if (bacnet_decode_object_id(p + c, rem - c, &otype, &oinst) < 0) return 0;
    p += c + 4; rem -= c + 4;

    c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
    if (c <= 0 || !ctx || tn != 1) return 0;
    if (bacnet_decode_unsigned(p + c, rem - c, lvt, &propid) < 0) return 0;
    /* (an optional context[2] array index is ignored) */

    const char *name = NULL; bool writable = false;
    bool is_device = (otype == BACNET_OBJ_DEVICE && oinst == dev->device_instance);
    if (!is_device && !io->info(otype, oinst, &name, &writable))
        return error_pdu(out, invoke, SVC_READ_PROPERTY, ECLASS_OBJECT, ECODE_UNKNOWN_OBJECT);

    /* Encode the requested property value into a scratch buffer first. */
    uint8_t v[64]; int vn = -1;
    switch (propid) {
    case PROP_PRESENT_VALUE:
        if (is_device) break;                /* device has no Present_Value */
        vn = encode_present_value(v, io, otype, oinst);
        break;
    case PROP_OBJECT_IDENTIFIER:
        vn = bacnet_encode_object_id(v, otype, oinst);
        break;
    case PROP_OBJECT_TYPE:
        vn = bacnet_encode_enumerated(v, otype);
        break;
    case PROP_OBJECT_NAME:
        vn = bacnet_encode_character_string(v, sizeof v,
                 is_device ? (dev->device_name ? dev->device_name : "") : (name ? name : ""));
        break;
    case PROP_STATUS_FLAGS: {
        bool valid = true;
        if (!is_device) io->get(otype, oinst, &valid);
        vn = bacnet_encode_status_flags(v, false, !valid, false, false);
        break;
    }
    default: break;
    }
    if (vn < 0)
        return error_pdu(out, invoke, SVC_READ_PROPERTY, ECLASS_PROPERTY, ECODE_UNKNOWN_PROPERTY);

    int n = put_npdu(out);
    out[n++] = PDU_COMPLEX_ACK;
    out[n++] = invoke;
    out[n++] = SVC_READ_PROPERTY;
    n += put_context_object_id(out + n, 0, otype, oinst);
    n += bacnet_encode_context_unsigned(out + n, 1, propid);
    n += bacnet_encode_opening_tag(out + n, 3);
    if (n + vn > out_cap) return 0;
    for (int i = 0; i < vn; ++i) out[n++] = v[i];
    n += bacnet_encode_closing_tag(out + n, 3);
    return n;
}

static int handle_write_property(const uint8_t *p, int rem, uint8_t invoke,
                                 const bacnet_object_io_t *io,
                                 uint8_t *out, uint16_t out_cap)
{
    (void)out_cap;
    uint8_t tn; bool ctx; uint32_t lvt;
    uint16_t otype; uint32_t oinst, propid = 0;

    int c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
    if (c <= 0 || !ctx || tn != 0 || lvt != 4) return 0;
    if (bacnet_decode_object_id(p + c, rem - c, &otype, &oinst) < 0) return 0;
    p += c + 4; rem -= c + 4;

    c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
    if (c <= 0 || !ctx || tn != 1) return 0;
    if (bacnet_decode_unsigned(p + c, rem - c, lvt, &propid) < 0) return 0;
    p += c + lvt; rem -= c + lvt;

    if (rem < 1 || p[0] != OPENING_TAG_3) return 0;    /* context[3] opening */
    p += 1; rem -= 1;

    /* application-tagged value: REAL, or Unsigned/Enumerated -> float */
    float value;
    c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
    if (c <= 0 || ctx) return 0;
    if (tn == BACNET_TAG_REAL) {
        if (bacnet_decode_real(p + c, rem - c, &value) < 0) return 0;
    } else if (tn == BACNET_TAG_UNSIGNED_INT || tn == BACNET_TAG_ENUMERATED) {
        uint32_t u; if (bacnet_decode_unsigned(p + c, rem - c, lvt, &u) < 0) return 0;
        value = (float)u;
    } else {
        return error_pdu(out, invoke, SVC_WRITE_PROPERTY, ECLASS_PROPERTY,
                         ECODE_VALUE_OUT_OF_RANGE);
    }

    if (propid != PROP_PRESENT_VALUE)
        return error_pdu(out, invoke, SVC_WRITE_PROPERTY, ECLASS_PROPERTY,
                         ECODE_WRITE_ACCESS_DENIED);

    const char *name; bool writable = false;
    if (!io->info(otype, oinst, &name, &writable))
        return error_pdu(out, invoke, SVC_WRITE_PROPERTY, ECLASS_OBJECT, ECODE_UNKNOWN_OBJECT);
    if (!writable)
        return error_pdu(out, invoke, SVC_WRITE_PROPERTY, ECLASS_PROPERTY,
                         ECODE_WRITE_ACCESS_DENIED);

    int r = io->set(otype, oinst, value);
    if (r == 1)
        return error_pdu(out, invoke, SVC_WRITE_PROPERTY, ECLASS_PROPERTY,
                         ECODE_VALUE_OUT_OF_RANGE);
    if (r == 2)
        return error_pdu(out, invoke, SVC_WRITE_PROPERTY, ECLASS_PROPERTY,
                         ECODE_WRITE_ACCESS_DENIED);

    int n = put_npdu(out);                 /* SimpleACK */
    out[n++] = PDU_SIMPLE_ACK;
    out[n++] = invoke;
    out[n++] = SVC_WRITE_PROPERTY;
    return n;
}

int bacnet_apdu_process(const uint8_t *in, uint16_t in_len,
                        const bacnet_device_info_t *dev,
                        const bacnet_object_io_t *io,
                        uint8_t *out, uint16_t out_cap)
{
    int off = npdu_apdu_offset(in, in_len);
    if (off < 0) return 0;
    const uint8_t *ap = in + off;
    int aplen = in_len - off;
    if (aplen < 2) return 0;
    uint8_t pdu = (uint8_t)(ap[0] & 0xF0);

    if (pdu == PDU_UNCONFIRMED) {
        if (ap[1] != SVC_WHO_IS) return 0;
        /* optional device-instance range (context[0] low, context[1] high) */
        const uint8_t *p = ap + 2; int rem = aplen - 2;
        if (rem > 0) {
            uint8_t tn; bool ctx; uint32_t lvt, lo = 0, hi = 0;
            int c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
            if (c > 0 && ctx && tn == 0 &&
                bacnet_decode_unsigned(p + c, rem - c, lvt, &lo) >= 0) {
                p += c + lvt; rem -= c + lvt;
                c = bacnet_decode_tag(p, rem, &tn, &ctx, &lvt);
                if (c > 0 && ctx && tn == 1 &&
                    bacnet_decode_unsigned(p + c, rem - c, lvt, &hi) >= 0) {
                    if (dev->device_instance < lo || dev->device_instance > hi) return 0;
                }
            }
        }
        int n = put_npdu(out);
        out[n++] = PDU_UNCONFIRMED;
        out[n++] = SVC_I_AM;
        n += bacnet_encode_object_id(out + n, BACNET_OBJ_DEVICE, dev->device_instance);
        n += bacnet_encode_unsigned(out + n, dev->max_apdu);
        n += bacnet_encode_enumerated(out + n, SEGMENTATION_NONE);
        n += bacnet_encode_unsigned(out + n, dev->vendor_id);
        return n;
    }

    if (pdu == PDU_CONFIRMED) {
        if (aplen < 4) return 0;
        uint8_t invoke = ap[2];
        uint8_t svc = ap[3];
        const uint8_t *p = ap + 4; int rem = aplen - 4;
        if (svc == SVC_READ_PROPERTY)
            return handle_read_property(p, rem, invoke, dev, io, out, out_cap);
        if (svc == SVC_WRITE_PROPERTY)
            return handle_write_property(p, rem, invoke, io, out, out_cap);
        int n = put_npdu(out);             /* Reject: unrecognized service */
        out[n++] = PDU_REJECT;
        out[n++] = invoke;
        out[n++] = REJECT_UNRECOGNIZED_SERVICE;
        return n;
    }
    return 0;
}
