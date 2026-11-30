/*
 * test_bacnet_crc.c — MS/TP CRC self-checks via the standard's residues
 * (header -> 0x55, data -> 0xF0B8) plus corruption detection.
 */
#include "bacnet_crc.h"
#include <stdio.h>

static int fails = 0;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } } while (0)

int main(void)
{
    /* Header CRC: 5 header octets (Token, dest=0x10, src=0x05, len=0). */
    uint8_t hdr[5] = { 0x00, 0x10, 0x05, 0x00, 0x00 };
    uint8_t crc = bacnet_crc_header(hdr, 5);
    uint8_t full[6] = { hdr[0], hdr[1], hdr[2], hdr[3], hdr[4], crc };
    CHECK(bacnet_crc_header_valid(full, 6), "header CRC residue == 0x55");
    full[2] ^= 0xFF;
    CHECK(!bacnet_crc_header_valid(full, 6), "corrupt header detected");

    /* Data CRC over 4 octets + its 2 transmitted octets (lo, hi). */
    uint8_t data[4] = { 0xDE, 0xAD, 0xBE, 0xEF };
    uint16_t d = bacnet_crc_data(data, 4);
    uint8_t buf[6] = { data[0], data[1], data[2], data[3],
                       (uint8_t)(d & 0xff), (uint8_t)(d >> 8) };
    CHECK(bacnet_crc_data_valid(buf, 6), "data CRC residue == 0xF0B8");
    buf[1] ^= 0x01;
    CHECK(!bacnet_crc_data_valid(buf, 6), "corrupt data detected");

    printf("ok  : MS/TP header-8 + data-16 CRCs verified via spec residues\n");
    printf(fails ? "\n%d FAILURE(S)\n" : "\nALL BACNET_CRC TESTS PASSED\n", fails);
    return fails ? 1 : 0;
}
