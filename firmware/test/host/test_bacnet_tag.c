/*
 * test_bacnet_tag.c — BACnet APDU primitive encode/decode: known byte patterns
 * (clause 20.2 examples) + decode round-trips.
 */
#include "bacnet_tag.h"
#include <stdio.h>
#include <math.h>

static int fails = 0;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } } while (0)

int main(void)
{
    uint8_t b[32];
    uint8_t tn; bool ctx; uint32_t lvt, u; uint16_t ot; uint32_t inst; float r;
    int n, c;

    /* unsigned 300 -> 0x22 0x01 0x2C */
    n = bacnet_encode_unsigned(b, 300);
    CHECK(n == 3 && b[0] == 0x22 && b[1] == 0x01 && b[2] == 0x2C, "unsigned 300 bytes");
    c = bacnet_decode_tag(b, n, &tn, &ctx, &lvt);
    CHECK(c == 1 && tn == BACNET_TAG_UNSIGNED_INT && !ctx && lvt == 2, "decode unsigned tag");
    CHECK(bacnet_decode_unsigned(b + c, n - c, lvt, &u) == 2 && u == 300, "decode unsigned value");

    /* object-id Device(8) instance 1001 -> 0xC4 02 00 03 E9 */
    n = bacnet_encode_object_id(b, 8, 1001);
    CHECK(n == 5 && b[0] == 0xC4 && b[1] == 0x02 && b[2] == 0x00 &&
          b[3] == 0x03 && b[4] == 0xE9, "object-id bytes");
    c = bacnet_decode_tag(b, n, &tn, &ctx, &lvt);
    CHECK(tn == BACNET_TAG_OBJECT_ID && lvt == 4, "decode object-id tag");
    CHECK(bacnet_decode_object_id(b + c, n - c, &ot, &inst) == 4 && ot == 8 && inst == 1001,
          "decode object-id value");

    /* real 23.45 */
    n = bacnet_encode_real(b, 23.45f);
    CHECK(n == 5 && b[0] == 0x44, "real tag + length");
    c = bacnet_decode_tag(b, n, &tn, &ctx, &lvt);
    CHECK(tn == BACNET_TAG_REAL && lvt == 4, "decode real tag");
    CHECK(bacnet_decode_real(b + c, n - c, &r) == 4 && fabsf(r - 23.45f) < 0.001f,
          "decode real value");

    /* enumerated 4 -> 0x91 0x04 */
    n = bacnet_encode_enumerated(b, 4);
    CHECK(n == 2 && b[0] == 0x91 && b[1] == 0x04, "enumerated 4 bytes");

    /* character string "ABC" -> 0x74 00 'A' 'B' 'C' */
    n = bacnet_encode_character_string(b, sizeof b, "ABC");
    CHECK(n == 5 && b[0] == 0x74 && b[1] == 0x00 && b[2] == 'A' && b[4] == 'C',
          "character string bytes");

    /* status flags {out-of-service} -> 0x82 04 10 */
    n = bacnet_encode_status_flags(b, false, false, false, true);
    CHECK(n == 3 && b[0] == 0x82 && b[1] == 0x04 && b[2] == 0x10, "status flags bitstring");

    /* context tags */
    n = bacnet_encode_context_unsigned(b, 1, 5);
    CHECK(n == 2 && b[0] == 0x19 && b[1] == 0x05, "context[1] unsigned 5");
    bacnet_encode_opening_tag(b, 3);
    CHECK(b[0] == 0x3E, "opening tag [3]");
    bacnet_encode_closing_tag(b, 3);
    CHECK(b[0] == 0x3F, "closing tag [3]");

    printf("ok  : BACnet tags (uint/enum/real/object-id/charstring/bitstring/context)\n");
    printf(fails ? "\n%d FAILURE(S)\n" : "\nALL BACNET_TAG TESTS PASSED\n", fails);
    return fails ? 1 : 0;
}
