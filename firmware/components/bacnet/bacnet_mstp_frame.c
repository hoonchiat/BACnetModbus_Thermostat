/*
 * bacnet_mstp_frame.c — MS/TP frame encode/decode.
 */
#include "bacnet_mstp_frame.h"
#include "bacnet_crc.h"
#include <string.h>

int mstp_frame_encode(uint8_t *out, size_t cap, uint8_t frame_type,
                      uint8_t dest, uint8_t src,
                      const uint8_t *data, uint16_t data_len)
{
    if (!out) return -1;
    size_t total = MSTP_HEADER_LEN + (data_len ? (size_t)data_len + 2 : 0);
    if (cap < total) return -1;

    out[0] = MSTP_PREAMBLE_1;
    out[1] = MSTP_PREAMBLE_2;
    out[2] = frame_type;
    out[3] = dest;
    out[4] = src;
    out[5] = (uint8_t)(data_len >> 8);
    out[6] = (uint8_t)(data_len & 0xff);
    out[7] = bacnet_crc_header(&out[2], 5);   /* over type,dest,src,len_hi,len_lo */

    if (data_len) {
        if (data) memcpy(&out[8], data, data_len);
        uint16_t dcrc = bacnet_crc_data(&out[8], data_len);
        out[8 + data_len]     = (uint8_t)(dcrc & 0xff);   /* low octet first */
        out[8 + data_len + 1] = (uint8_t)(dcrc >> 8);
    }
    return (int)total;
}

int mstp_frame_decode(const uint8_t *buf, size_t len, mstp_frame_t *out)
{
    if (!buf || !out) return -1;
    if (len < MSTP_HEADER_LEN) return 0;                       /* need header */
    if (buf[0] != MSTP_PREAMBLE_1 || buf[1] != MSTP_PREAMBLE_2) return -1;

    /* header octets buf[2..6] + received CRC buf[7] must give residue 0x55 */
    if (!bacnet_crc_header_valid(&buf[2], 6)) return -1;

    uint16_t data_len = (uint16_t)((buf[5] << 8) | buf[6]);
    out->frame_type  = buf[2];
    out->destination = buf[3];
    out->source      = buf[4];

    if (data_len == 0) {
        out->data = NULL;
        out->data_len = 0;
        return MSTP_HEADER_LEN;
    }

    size_t total = (size_t)MSTP_HEADER_LEN + data_len + 2;
    if (len < total) return 0;                                 /* need body */
    /* data octets + 2 received CRC octets must give residue 0xF0B8 */
    if (!bacnet_crc_data_valid(&buf[8], (size_t)data_len + 2)) return -1;

    out->data = &buf[8];
    out->data_len = data_len;
    return (int)total;
}
