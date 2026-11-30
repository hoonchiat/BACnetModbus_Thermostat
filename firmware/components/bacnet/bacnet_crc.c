/*
 * bacnet_crc.c — MS/TP CRCs per ASHRAE 135 clause 9.2 (implemented from spec).
 */
#include "bacnet_crc.h"

uint8_t bacnet_crc_header_update(uint8_t crc, uint8_t data)
{
    uint16_t x = (uint16_t)(crc ^ data);
    /* XOR of the term rows in the standard's table, done by shifts. */
    x = (uint16_t)(x ^ (x << 1) ^ (x << 2) ^ (x << 3) ^
                   (x << 4) ^ (x << 5) ^ (x << 6) ^ (x << 7));
    return (uint8_t)((x & 0xfe) ^ ((x >> 8) & 1));
}

uint8_t bacnet_crc_header(const uint8_t *buf, size_t len)
{
    uint8_t crc = 0xFF;
    for (size_t i = 0; i < len; ++i) crc = bacnet_crc_header_update(crc, buf[i]);
    return (uint8_t)~crc;
}

bool bacnet_crc_header_valid(const uint8_t *buf, size_t len)
{
    uint8_t crc = 0xFF;
    for (size_t i = 0; i < len; ++i) crc = bacnet_crc_header_update(crc, buf[i]);
    return crc == 0x55;
}

uint16_t bacnet_crc_data_update(uint16_t crc, uint8_t data)
{
    uint16_t crc_low = (uint16_t)((crc & 0xff) ^ data);
    return (uint16_t)((crc >> 8) ^ (crc_low << 8) ^ (crc_low << 3) ^
                      (crc_low << 12) ^ (crc_low >> 4) ^ (crc_low & 0x0f) ^
                      ((crc_low & 0x0f) << 7));
}

uint16_t bacnet_crc_data(const uint8_t *buf, size_t len)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) crc = bacnet_crc_data_update(crc, buf[i]);
    return (uint16_t)~crc;
}

bool bacnet_crc_data_valid(const uint8_t *buf, size_t len)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) crc = bacnet_crc_data_update(crc, buf[i]);
    return crc == 0xF0B8;
}
