/*
 * bacnet_mstp_fsm — MS/TP master-node state machine (ASHRAE 135 clause 9.5.6),
 * reduced to the operational paths a server node needs. Pure and host-testable:
 * it consumes CRC-valid frames and silence-timer ticks and emits one action for
 * the caller to perform (send a frame, or answer a request). Timing is injected
 * by the caller (elapsed silence in ms), so there is no hardware dependency.
 *
 * Covered: receive/pass token, answer Poll-For-Master, discover a successor via
 * Poll-For-Master, deliver BACnet-Data requests to the application, and claim
 * the bus when no token is seen (sole-master bootstrap). Retry/abort/duplicate-
 * token handling and Nmax_info_frames origination are later refinements, tuned
 * on hardware; the frame *content* is produced by the host-tested bacnet_apdu.
 */
#ifndef BACNET_MSTP_FSM_H
#define BACNET_MSTP_FSM_H

#include <stdint.h>
#include <stdbool.h>
#include "bacnet_mstp_frame.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    MSTP_S_IDLE = 0,
    MSTP_S_PASS_TOKEN,
    MSTP_S_POLL_FOR_MASTER,
    MSTP_S_ANSWER_DATA_REQUEST,
};

typedef struct {
    uint8_t ts;            /* this station (our MAC)            */
    uint8_t nmax_master;
    uint8_t ns;            /* next station (successor)          */
    uint8_t ps;            /* poll station                      */
    uint8_t token_count;   /* frames since last Poll-For-Master */
    bool    sole_master;
    int     state;
} mstp_master_t;

typedef enum {
    MSTP_ACT_NONE = 0,
    MSTP_ACT_SEND_FRAME,     /* send an MS/TP control frame (no data)        */
    MSTP_ACT_ANSWER_REQUEST, /* run the APDU handler on req and reply to dest */
} mstp_act_kind_t;

typedef struct {
    mstp_act_kind_t kind;
    uint8_t         frame_type;   /* MSTP_FRAME_* for SEND_FRAME             */
    uint8_t         dest;         /* destination MAC (reply dest for ANSWER) */
    const uint8_t  *req;          /* ANSWER_REQUEST: request APDU payload    */
    uint16_t        req_len;
} mstp_action_t;

void mstp_master_init(mstp_master_t *m, uint8_t ts, uint8_t nmax_master);

/* Feed one CRC-valid received frame; fills *act (kind NONE if nothing to do). */
void mstp_master_rx(mstp_master_t *m, const mstp_frame_t *f, mstp_action_t *act);

/* Feed the current silence time (ms since last bus activity); fills *act. */
void mstp_master_silence(mstp_master_t *m, uint32_t silence_ms, mstp_action_t *act);

#ifdef __cplusplus
}
#endif

#endif /* BACNET_MSTP_FSM_H */
