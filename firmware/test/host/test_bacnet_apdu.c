/*
 * test_bacnet_apdu.c — BACnet server request handling: Who-Is -> I-Am,
 * ReadProperty(Present_Value), WriteProperty(Present_Value), and error paths,
 * driven through a mock object table.
 */
#include "bacnet_apdu.h"
#include "bacnet_tag.h"

#include <stdio.h>
#include <string.h>
#include <math.h>

static int fails = 0;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } } while (0)

/* --- mock object table: AI0 (ro, 23.45), AV0 (rw, 20.0) --- */
static float g_set_value; static int g_set_calls; static uint16_t g_set_type;
static bool mock_info(uint16_t t, uint32_t i, const char **name, bool *w)
{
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
    if (t == 2 && i == 0) { g_set_value = v; g_set_type = t; g_set_calls++; return 0; }
    return 2;   /* write-access-denied for anything else */
}

static const bacnet_object_io_t IO = { mock_info, mock_get, mock_set };
static const bacnet_device_info_t DEV = { 1001, "THERMOSTAT", 0, 480 };

/* append a context[0] object-id (tag 0, len 4) */
static int ctx_objid(uint8_t *b, uint16_t type, uint32_t inst)
{
    b[0] = 0x0C;
    uint32_t v = (((uint32_t)type & 0x3FF) << 22) | (inst & 0x3FFFFF);
    b[1] = (uint8_t)(v >> 24); b[2] = (uint8_t)(v >> 16);
    b[3] = (uint8_t)(v >> 8);  b[4] = (uint8_t)v;
    return 5;
}

int main(void)
{
    uint8_t out[256];
    int n;

    /* 1) Who-Is (no range) -> I-Am */
    uint8_t whois[] = { 0x01, 0x00, 0x10, 0x08 };
    n = bacnet_apdu_process(whois, sizeof whois, &DEV, &IO, out, sizeof out);
    CHECK(n > 0 && out[0] == 0x01 && out[2] == 0x10 && out[3] == 0x00, "Who-Is -> I-Am PDU");
    uint16_t ot; uint32_t oi;
    CHECK(out[4] == 0xC4 && bacnet_decode_object_id(out + 5, 4, &ot, &oi) == 4 &&
          ot == BACNET_OBJ_DEVICE && oi == 1001, "I-Am carries Device object-id 1001");

    /* 2) ReadProperty(AI0, Present_Value) -> ComplexACK with REAL 23.45 */
    uint8_t rp[32]; int m = 0;
    rp[m++] = 0x01; rp[m++] = 0x00;                  /* NPDU */
    rp[m++] = 0x00; rp[m++] = 0x05; rp[m++] = 0x01; rp[m++] = 0x0C;  /* conf, maxapdu, invoke1, svc12 */
    m += ctx_objid(rp + m, 0, 0);                    /* AI0 */
    m += bacnet_encode_context_unsigned(rp + m, 1, 85);  /* Present_Value */
    n = bacnet_apdu_process(rp, m, &DEV, &IO, out, sizeof out);
    CHECK(n > 0 && out[2] == 0x30 && out[3] == 0x01 && out[4] == 0x0C, "RP -> ComplexACK");
    /* header(5) + objid(5) + ctx-prop(2) + opening(1) => REAL tag at out[2+3+5+2+1]=out[13] */
    CHECK(out[13] == 0x44, "ACK value is a REAL");
    float r; bacnet_decode_real(out + 14, 4, &r);
    CHECK(fabsf(r - 23.45f) < 0.01f, "RP returns 23.45");
    CHECK(out[18] == 0x3F, "ACK closes context[3]");

    /* 3) WriteProperty(AV0, Present_Value, 21.5) -> SimpleACK + set() called */
    g_set_calls = 0;
    uint8_t wp[40]; m = 0;
    wp[m++] = 0x01; wp[m++] = 0x00;
    wp[m++] = 0x00; wp[m++] = 0x05; wp[m++] = 0x02; wp[m++] = 0x0F;  /* conf, invoke2, svc15 */
    m += ctx_objid(wp + m, 2, 0);                    /* AV0 */
    m += bacnet_encode_context_unsigned(wp + m, 1, 85);
    wp[m++] = 0x3E;                                  /* opening [3] */
    m += bacnet_encode_real(wp + m, 21.5f);
    wp[m++] = 0x3F;                                  /* closing [3] */
    n = bacnet_apdu_process(wp, m, &DEV, &IO, out, sizeof out);
    CHECK(n == 5 && out[2] == 0x20 && out[3] == 0x02 && out[4] == 0x0F, "WP -> SimpleACK");
    CHECK(g_set_calls == 1 && g_set_type == 2 && fabsf(g_set_value - 21.5f) < 0.01f,
          "WP applied 21.5 to AV0");

    /* 4) ReadProperty of an unknown object -> Error */
    uint8_t rpe[32]; m = 0;
    rpe[m++] = 0x01; rpe[m++] = 0x00;
    rpe[m++] = 0x00; rpe[m++] = 0x05; rpe[m++] = 0x03; rpe[m++] = 0x0C;
    m += ctx_objid(rpe + m, 2, 99);                  /* AV99 (absent) */
    m += bacnet_encode_context_unsigned(rpe + m, 1, 85);
    n = bacnet_apdu_process(rpe, m, &DEV, &IO, out, sizeof out);
    CHECK(n > 0 && out[2] == 0x50, "unknown object -> Error PDU");

    /* 5) WriteProperty to a read-only object -> Error */
    g_set_calls = 0;
    uint8_t wpe[40]; m = 0;
    wpe[m++] = 0x01; wpe[m++] = 0x00;
    wpe[m++] = 0x00; wpe[m++] = 0x05; wpe[m++] = 0x04; wpe[m++] = 0x0F;
    m += ctx_objid(wpe + m, 0, 0);                   /* AI0 is read-only */
    m += bacnet_encode_context_unsigned(wpe + m, 1, 85);
    wpe[m++] = 0x3E; m += bacnet_encode_real(wpe + m, 9.0f); wpe[m++] = 0x3F;
    n = bacnet_apdu_process(wpe, m, &DEV, &IO, out, sizeof out);
    CHECK(out[2] == 0x50 && g_set_calls == 0, "write to read-only -> Error, set() not called");

    printf("ok  : Who-Is/I-Am, ReadProperty, WriteProperty + error paths\n");
    printf(fails ? "\n%d FAILURE(S)\n" : "\nALL BACNET_APDU TESTS PASSED\n", fails);
    return fails ? 1 : 0;
}
