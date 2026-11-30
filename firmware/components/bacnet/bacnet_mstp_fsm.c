/*
 * bacnet_mstp_fsm.c — reduced MS/TP master-node state machine. See header.
 */
#include "bacnet_mstp_fsm.h"

#define NPOLL           50       /* token cycles between Poll-For-Master sweeps */
#define T_NO_TOKEN_MS   500      /* silence before assuming no token on the bus  */

static uint8_t next_poll(const mstp_master_t *m, uint8_t from)
{
    return (uint8_t)((from + 1) % ((unsigned)m->nmax_master + 1));
}

void mstp_master_init(mstp_master_t *m, uint8_t ts, uint8_t nmax_master)
{
    m->ts = ts;
    m->nmax_master = nmax_master ? nmax_master : 127;
    m->ns = ts;              /* successor unknown -> poll to discover */
    m->ps = ts;
    m->token_count = 0;
    m->sole_master = false;
    m->state = MSTP_S_IDLE;
}

void mstp_master_rx(mstp_master_t *m, const mstp_frame_t *f, mstp_action_t *act)
{
    act->kind = MSTP_ACT_NONE;
    bool to_us = (f->destination == m->ts);
    bool bcast = (f->destination == MSTP_BROADCAST);
    if (!to_us && !bcast) {
        /* traffic between other stations: the bus has other masters */
        m->sole_master = false;
        return;
    }

    switch (f->frame_type) {
    case MSTP_FRAME_TOKEN:
        if (!to_us) break;
        m->sole_master = false;
        m->token_count++;
        if (m->ns == m->ts || m->token_count >= NPOLL) {
            /* time to (re)discover a successor */
            m->token_count = 0;
            m->ps = next_poll(m, m->ts);
            m->state = MSTP_S_POLL_FOR_MASTER;
            act->kind = MSTP_ACT_SEND_FRAME;
            act->frame_type = MSTP_FRAME_POLL_FOR_MASTER;
            act->dest = m->ps;
        } else {
            m->state = MSTP_S_PASS_TOKEN;
            act->kind = MSTP_ACT_SEND_FRAME;
            act->frame_type = MSTP_FRAME_TOKEN;
            act->dest = m->ns;
        }
        break;

    case MSTP_FRAME_POLL_FOR_MASTER:
        if (!to_us) break;
        act->kind = MSTP_ACT_SEND_FRAME;
        act->frame_type = MSTP_FRAME_REPLY_TO_POLL_FOR_MASTER;
        act->dest = f->source;
        break;

    case MSTP_FRAME_REPLY_TO_POLL_FOR_MASTER:
        if (to_us && m->state == MSTP_S_POLL_FOR_MASTER) {
            m->ns = f->source;           /* found our successor */
            m->state = MSTP_S_PASS_TOKEN;
            act->kind = MSTP_ACT_SEND_FRAME;
            act->frame_type = MSTP_FRAME_TOKEN;
            act->dest = m->ns;
        }
        break;

    case MSTP_FRAME_BACNET_DATA_EXPECTING_REPLY:
        if (!to_us) break;               /* a reply is expected -> must be unicast to us */
        m->state = MSTP_S_ANSWER_DATA_REQUEST;
        act->kind = MSTP_ACT_ANSWER_REQUEST;
        act->dest = f->source;
        act->req = f->data;
        act->req_len = f->data_len;
        break;

    case MSTP_FRAME_BACNET_DATA_NOT_EXPECTING_REPLY:
        /* e.g. a broadcast Who-Is: the APDU layer decides whether to answer
         * (I-Am) and the reply goes back the way it came. */
        act->kind = MSTP_ACT_ANSWER_REQUEST;
        act->dest = bcast ? MSTP_BROADCAST : f->source;
        act->req = f->data;
        act->req_len = f->data_len;
        break;

    default:
        break;
    }
}

void mstp_master_silence(mstp_master_t *m, uint32_t silence_ms, mstp_action_t *act)
{
    act->kind = MSTP_ACT_NONE;
    if (silence_ms > T_NO_TOKEN_MS) {
        /* no token seen -> claim the bus and look for other masters */
        m->sole_master = true;
        m->ps = next_poll(m, m->ts);
        m->state = MSTP_S_POLL_FOR_MASTER;
        act->kind = MSTP_ACT_SEND_FRAME;
        act->frame_type = MSTP_FRAME_POLL_FOR_MASTER;
        act->dest = m->ps;
    }
}
