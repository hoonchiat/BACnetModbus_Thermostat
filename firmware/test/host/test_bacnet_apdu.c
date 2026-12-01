/*
 * test_bacnet_apdu.c — BACnet server (Protocol_Revision 23): Who-Is/I-Am,
 * ReadProperty (incl. Protocol_Revision, Object_List array), WriteProperty,
 * ReadPropertyMultiple, and error paths — through a mock object table.
 */
#include "bacnet_apdu.h"
#include "bacnet_tag.h"

#include <stdio.h>
#include <string.h>
#include <math.h>

static int fails = 0;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } } while (0)

/* mock: AI0 (ro, 23.45, deg-C) and AV0 (rw, 20.0, deg-C). */
static float g_set_value; static int g_set_calls;
static uint32_t mock_count(void) { return 2; }
static bool mock_at(uint32_t idx, uint16_t *t, uint32_t *i)
{
    if (idx == 0) { *t = 0; *i = 0; return true; }
    if (idx == 1) { *t = 2; *i = 0; return true; }
    return false;
}
static bool mock_info(uint16_t t, uint32_t i, const char **name, bool *w,
                      uint16_t *units, uint16_t *ns)
{
    *units = 62 /* deg-C */; *ns = 0;
    if (t == 0 && i == 0) { *name = "ROOM TEMP"; *w = false; return true; }
    if (t == 2 && i == 0) { *name = "HEAT SP";   *w = true;  return true; }
    return false;
}
static float mock_get(uint16_t t, uint32_t i, bool *valid)
{
    *valid = true;
    if (t == 0 && i == 0) return 23.45f;
    if (t == 2 && i == 0) return 20.0f;
    return 0.0f;
}
static int mock_set(uint16_t t, uint32_t i, float v)
{
    if (t == 2 && i == 0) { g_set_value = v; g_set_calls++; return 0; }
    return 2;
}
static const bacnet_object_io_t IO = { mock_count, mock_at, mock_info, mock_get, mock_set };
static const bacnet_device_info_t DEV = { 1001, "THERMOSTAT", 0, 480 };

static int ctx_objid(uint8_t *b, uint16_t type, uint32_t inst)
{
    b[0] = 0x0C;
    uint32_t v = (((uint32_t)type & 0x3FF) << 22) | (inst & 0x3FFFFF);
    b[1] = (uint8_t)(v >> 24); b[2] = (uint8_t)(v >> 16);
    b[3] = (uint8_t)(v >> 8);  b[4] = (uint8_t)v;
    return 5;
}
static bool contains(const uint8_t *h, int hl, const uint8_t *n, int nl)
{
    for (int i = 0; i + nl <= hl; ++i) if (!memcmp(h + i, n, nl)) return true;
    return false;
}

int main(void)
{
    uint8_t out[256];
    int n;
    bacnet_runtime_t rt = {0};

    /* Who-Is -> I-Am */
    uint8_t whois[] = { 0x01, 0x00, 0x10, 0x08 };
    n = bacnet_apdu_process(whois, sizeof whois, &DEV, &IO, &rt, out, sizeof out);
    uint16_t ot; uint32_t oi;
    CHECK(n > 0 && out[2] == 0x10 && out[3] == 0x00 && out[4] == 0xC4 &&
          bacnet_decode_object_id(out + 5, 4, &ot, &oi) == 4 && ot == 8 && oi == 1001,
          "Who-Is -> I-Am (Device 1001)");

    /* ReadProperty(AI0, Present_Value) -> REAL 23.45 */
    uint8_t rp[32]; int m = 0;
    rp[m++] = 0x01; rp[m++] = 0x00; rp[m++] = 0x00; rp[m++] = 0x05; rp[m++] = 0x01; rp[m++] = 0x0C;
    m += ctx_objid(rp + m, 0, 0);
    m += bacnet_encode_context_unsigned(rp + m, 1, 85);
    n = bacnet_apdu_process(rp, m, &DEV, &IO, &rt, out, sizeof out);
    CHECK(out[2] == 0x30 && out[13] == 0x44, "RP AI0 Present_Value -> ComplexACK REAL");
    float r; bacnet_decode_real(out + 14, 4, &r);
    CHECK(fabsf(r - 23.45f) < 0.01f, "RP returns 23.45");

    /* ReadProperty(Device, Protocol_Revision=139) -> Unsigned 23  (Rev-23!) */
    m = 0;
    rp[m++] = 0x01; rp[m++] = 0x00; rp[m++] = 0x00; rp[m++] = 0x05; rp[m++] = 0x01; rp[m++] = 0x0C;
    m += ctx_objid(rp + m, 8, 1001);
    m += bacnet_encode_context_unsigned(rp + m, 1, 139);
    n = bacnet_apdu_process(rp, m, &DEV, &IO, &rt, out, sizeof out);
    uint8_t want_rev[] = { 0x3E, 0x21, 0x17, 0x3F };   /* open [3], Unsigned 23, close */
    CHECK(out[2] == 0x30 && contains(out, n, want_rev, 4), "Protocol_Revision == 23");

    /* ReadProperty(Device, Object_List, index 0) -> count 3 (device + 2 objects) */
    m = 0;
    rp[m++] = 0x01; rp[m++] = 0x00; rp[m++] = 0x00; rp[m++] = 0x05; rp[m++] = 0x01; rp[m++] = 0x0C;
    m += ctx_objid(rp + m, 8, 1001);
    m += bacnet_encode_context_unsigned(rp + m, 1, 76);       /* object-list */
    m += bacnet_encode_context_unsigned(rp + m, 2, 0);        /* array index 0 = count */
    n = bacnet_apdu_process(rp, m, &DEV, &IO, &rt, out, sizeof out);
    uint8_t want_cnt[] = { 0x3E, 0x21, 0x03, 0x3F };
    CHECK(out[2] == 0x30 && contains(out, n, want_cnt, 4), "Object_List count == 3");

    /* ReadProperty(AI0, Property_List) -> ComplexACK */
    m = 0;
    rp[m++] = 0x01; rp[m++] = 0x00; rp[m++] = 0x00; rp[m++] = 0x05; rp[m++] = 0x01; rp[m++] = 0x0C;
    m += ctx_objid(rp + m, 0, 0);
    m += bacnet_encode_context_unsigned(rp + m, 1, 371);      /* property-list */
    n = bacnet_apdu_process(rp, m, &DEV, &IO, &rt, out, sizeof out);
    CHECK(out[2] == 0x30 && n > 8, "Property_List readable");

    /* WriteProperty(AV0, Present_Value, 21.5) -> SimpleACK */
    g_set_calls = 0;
    uint8_t wp[40]; m = 0;
    wp[m++] = 0x01; wp[m++] = 0x00; wp[m++] = 0x00; wp[m++] = 0x05; wp[m++] = 0x02; wp[m++] = 0x0F;
    m += ctx_objid(wp + m, 2, 0);
    m += bacnet_encode_context_unsigned(wp + m, 1, 85);
    wp[m++] = 0x3E; m += bacnet_encode_real(wp + m, 21.5f); wp[m++] = 0x3F;
    n = bacnet_apdu_process(wp, m, &DEV, &IO, &rt, out, sizeof out);
    CHECK(n == 5 && out[2] == 0x20 && g_set_calls == 1 && fabsf(g_set_value - 21.5f) < 0.01f,
          "WP AV0 -> SimpleACK, applied 21.5");

    /* ReadPropertyMultiple(Device, [Protocol_Revision]) -> ComplexACK svc 14 */
    uint8_t rpm[32]; m = 0;
    rpm[m++] = 0x01; rpm[m++] = 0x00; rpm[m++] = 0x00; rpm[m++] = 0x05; rpm[m++] = 0x03; rpm[m++] = 0x0E;
    m += ctx_objid(rpm + m, 8, 1001);
    rpm[m++] = 0x1E;                                          /* [1] opening */
    m += bacnet_encode_context_unsigned(rpm + m, 0, 139);     /* property-id */
    rpm[m++] = 0x1F;                                          /* [1] closing */
    n = bacnet_apdu_process(rpm, m, &DEV, &IO, &rt, out, sizeof out);
    uint8_t want_rev_rpm[] = { 0x4E, 0x21, 0x17, 0x4F };  /* [4] value wrapper */
    CHECK(out[2] == 0x30 && out[4] == 14 && contains(out, n, want_rev_rpm, 4),
          "RPM Device Protocol_Revision -> 23");

    /* Errors */
    m = 0;
    rp[m++] = 0x01; rp[m++] = 0x00; rp[m++] = 0x00; rp[m++] = 0x05; rp[m++] = 0x04; rp[m++] = 0x0C;
    m += ctx_objid(rp + m, 2, 99);
    m += bacnet_encode_context_unsigned(rp + m, 1, 85);
    n = bacnet_apdu_process(rp, m, &DEV, &IO, &rt, out, sizeof out);
    CHECK(out[2] == 0x50, "unknown object -> Error");

    /* DeviceCommunicationControl: disable -> SimpleACK, then traffic suppressed */
    uint8_t dcc[16]; m = 0;
    dcc[m++] = 0x01; dcc[m++] = 0x00; dcc[m++] = 0x00; dcc[m++] = 0x05; dcc[m++] = 0x05; dcc[m++] = 0x11;
    m += bacnet_encode_context_unsigned(dcc + m, 1, 1);   /* enable-disable = disable */
    n = bacnet_apdu_process(dcc, m, &DEV, &IO, &rt, out, sizeof out);
    CHECK(n == 5 && out[2] == 0x20 && out[4] == 0x11 && rt.comms_state == 1, "DCC disable -> SimpleACK");
    n = bacnet_apdu_process(whois, sizeof whois, &DEV, &IO, &rt, out, sizeof out);
    CHECK(n == 0, "comms disabled -> Who-Is suppressed");
    m = 0;
    dcc[m++] = 0x01; dcc[m++] = 0x00; dcc[m++] = 0x00; dcc[m++] = 0x05; dcc[m++] = 0x06; dcc[m++] = 0x11;
    m += bacnet_encode_context_unsigned(dcc + m, 1, 0);   /* enable */
    n = bacnet_apdu_process(dcc, m, &DEV, &IO, &rt, out, sizeof out);
    CHECK(out[2] == 0x20 && rt.comms_state == 0, "DCC enable -> re-enabled");

    /* ReinitializeDevice coldstart -> SimpleACK + reinit request */
    uint8_t rd[12]; m = 0;
    rd[m++] = 0x01; rd[m++] = 0x00; rd[m++] = 0x00; rd[m++] = 0x05; rd[m++] = 0x07; rd[m++] = 0x14;
    m += bacnet_encode_context_unsigned(rd + m, 0, 0);    /* reinit state = coldstart */
    n = bacnet_apdu_process(rd, m, &DEV, &IO, &rt, out, sizeof out);
    CHECK(n == 5 && out[2] == 0x20 && out[4] == 0x14 && rt.reinit_request,
          "RD coldstart -> SimpleACK + reinit flag");

    printf("ok  : Rev-23 server — Who-Is/RP/RPM/WP, Object_List, Property_List\n");
    printf(fails ? "\n%d FAILURE(S)\n" : "\nALL BACNET_APDU TESTS PASSED\n", fails);
    return fails ? 1 : 0;
}
