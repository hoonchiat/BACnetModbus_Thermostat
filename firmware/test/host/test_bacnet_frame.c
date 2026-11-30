/*
 * test_bacnet_frame.c — MS/TP frame encode/decode round-trips + error paths.
 */
#include "bacnet_mstp_frame.h"
#include <stdio.h>
#include <string.h>

static int fails = 0;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } } while (0)

int main(void)
{
    uint8_t out[64];
    mstp_frame_t f;

    /* Token frame (no data). */
    int n = mstp_frame_encode(out, sizeof out, MSTP_FRAME_TOKEN, 0x10, 0x05, NULL, 0);
    CHECK(n == 8, "token frame is 8 bytes");
    CHECK(out[0] == 0x55 && out[1] == 0xFF && out[2] == MSTP_FRAME_TOKEN, "preamble + type");
    int d = mstp_frame_decode(out, n, &f);
    CHECK(d == 8 && f.frame_type == MSTP_FRAME_TOKEN && f.destination == 0x10 &&
          f.source == 0x05 && f.data_len == 0, "decode token frame");

    /* Data frame. */
    uint8_t payload[5] = { 1, 2, 3, 4, 5 };
    n = mstp_frame_encode(out, sizeof out, MSTP_FRAME_BACNET_DATA_NOT_EXPECTING_REPLY,
                          0xFF, 0x01, payload, 5);
    CHECK(n == 8 + 5 + 2, "data frame is header+data+2 CRC");
    d = mstp_frame_decode(out, n, &f);
    CHECK(d == n && f.data_len == 5 && f.data && memcmp(f.data, payload, 5) == 0,
          "decode data frame round-trip");

    /* Incomplete inputs return 0. */
    CHECK(mstp_frame_decode(out, 4, &f) == 0, "short header -> 0");
    CHECK(mstp_frame_decode(out, 8 + 5, &f) == 0, "missing data CRC -> 0");

    /* Corruption / bad preamble return -1. */
    uint8_t tok[8];
    mstp_frame_encode(tok, sizeof tok, MSTP_FRAME_TOKEN, 0x10, 0x05, NULL, 0);
    uint8_t bad[8]; memcpy(bad, tok, 8); bad[7] ^= 0xFF;
    CHECK(mstp_frame_decode(bad, 8, &f) == -1, "corrupt header CRC -> -1");
    memcpy(bad, tok, 8); bad[0] = 0x00;
    CHECK(mstp_frame_decode(bad, 8, &f) == -1, "bad preamble -> -1");

    printf("ok  : MS/TP token + data frames encode/decode, errors handled\n");
    printf(fails ? "\n%d FAILURE(S)\n" : "\nALL BACNET_FRAME TESTS PASSED\n", fails);
    return fails ? 1 : 0;
}
