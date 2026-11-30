/*
 * bacnet_crc — MS/TP Header CRC-8 and Data CRC-16 (ASHRAE 135 clause 9.2).
 *
 * Implemented from the standard's algorithm (not copied from any GPL stack), so
 * this stays Apache-2.0. Pure C, host-testable. The canonical self-checks are
 * the residues: running the header CRC over the 5 header octets + the received
 * CRC octet yields 0x55; running the data CRC over the data + its 2 CRC octets
 * yields 0xF0B8.
 */
#ifndef BACNET_CRC_H
#define BACNET_CRC_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Accumulate one octet into the running header CRC (seed 0xFF). */
uint8_t bacnet_crc_header_update(uint8_t crc, uint8_t data);
/* Transmitted header CRC octet over `len` header octets (ones-complement). */
uint8_t bacnet_crc_header(const uint8_t *buf, size_t len);
/* True if `buf` (header octets followed by the received CRC octet) checks out. */
bool    bacnet_crc_header_valid(const uint8_t *buf, size_t len);

/* Accumulate one octet into the running data CRC (seed 0xFFFF). */
uint16_t bacnet_crc_data_update(uint16_t crc, uint8_t data);
/* Transmitted data CRC value over `len` data octets (ones-complement; send
 * low octet first). */
uint16_t bacnet_crc_data(const uint8_t *buf, size_t len);
/* True if `buf` (data octets followed by the 2 received CRC octets, lo then hi)
 * checks out. */
bool     bacnet_crc_data_valid(const uint8_t *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* BACNET_CRC_H */
