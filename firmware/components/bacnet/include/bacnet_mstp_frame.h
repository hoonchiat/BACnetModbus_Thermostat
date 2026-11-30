/*
 * bacnet_mstp_frame — MS/TP frame codec (ASHRAE 135 clause 9.3). Pure C.
 *
 * Frame = 0x55 0xFF type dest src len_hi len_lo header_crc [data data_crc_lo data_crc_hi]
 * Data + data CRC are present only when len > 0.
 */
#ifndef BACNET_MSTP_FRAME_H
#define BACNET_MSTP_FRAME_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MSTP_PREAMBLE_1 0x55
#define MSTP_PREAMBLE_2 0xFF
#define MSTP_HEADER_LEN 8

enum {
    MSTP_FRAME_TOKEN = 0,
    MSTP_FRAME_POLL_FOR_MASTER = 1,
    MSTP_FRAME_REPLY_TO_POLL_FOR_MASTER = 2,
    MSTP_FRAME_TEST_REQUEST = 3,
    MSTP_FRAME_TEST_RESPONSE = 4,
    MSTP_FRAME_BACNET_DATA_EXPECTING_REPLY = 5,
    MSTP_FRAME_BACNET_DATA_NOT_EXPECTING_REPLY = 6,
    MSTP_FRAME_REPLY_POSTPONED = 7,
};

#define MSTP_BROADCAST 0xFF

typedef struct {
    uint8_t  frame_type;
    uint8_t  destination;
    uint8_t  source;
    const uint8_t *data;    /* points into the source buffer; NULL if data_len==0 */
    uint16_t data_len;
} mstp_frame_t;

/* Encode a frame into `out` (capacity `cap`). Returns total bytes written, or
 * -1 if the buffer is too small. `data` may be NULL when `data_len` == 0. */
int mstp_frame_encode(uint8_t *out, size_t cap, uint8_t frame_type,
                      uint8_t dest, uint8_t src,
                      const uint8_t *data, uint16_t data_len);

/* Decode one frame from the front of `buf`. Returns:
 *   >0  total frame length consumed (fields written to *out),
 *    0  incomplete (need more bytes),
 *   -1  invalid (bad preamble or CRC).
 * `out->data` points into `buf`. */
int mstp_frame_decode(const uint8_t *buf, size_t len, mstp_frame_t *out);

#ifdef __cplusplus
}
#endif

#endif /* BACNET_MSTP_FRAME_H */
