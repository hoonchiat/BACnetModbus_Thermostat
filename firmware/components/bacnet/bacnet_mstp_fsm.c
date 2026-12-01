/*
 * bacnet_mstp_fsm.c — reduced MS/TP master-node state machine. See header.
 *
 * Timing is injected (silence ms) rather than measured here, so the logic is
 * pure and host-tested; the actual millisecond thresholds are approximate and
 * finalised on hardware with a scope.
 */
#include "bacnet_mstp_fsm.h"

#define NPOLL           50       /* token cycles between Poll-For-Master sweeps */
#define T_USAGE_MS      20       /* wait for a successor/PFM reply (Tusage)      */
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
        m->sole_master = false;   /* other stations are active on the bus */
        return;
    }

    switch (f->frame_type) {
    case MSTP_FRAME_TOKEN:
        if (!to_us) break;
        m->sole_master = false;
        m->token_count++;
        if (m->ns == m->ts || m->token_count >= NPOLL) {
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
            m->sole_master = false;
            m->state = MSTP_S_PASS_TOKEN;
            act->kind = MSTP_ACT_SEND_FRAME;
            act->frame_type = MSTP_FRAME_TOKEN;
            act->dest = m->ns;
        }
        break;

    case MSTP_FRAME_BACNET_DATA_EXPECTING_REPLY:
        if (!to_us) break;
        m->state = MSTP_S_ANSWER_DATA_REQUEST;
        act->kind = MSTP_ACT_ANSWER_REQUEST;
        act->dest = f->source;
        act->req = f->data;
        act->req_len = f->data_len;
        break;

    case MSTP_FRAME_BACNET_DATA_NOT_EXPECTING_REPLY:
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

    if (m->state == MSTP_S_POLL_FOR_MASTER) {
        if (silence_ms <= T_USAGE_MS) return;        /* still waiting for a reply */
        m->ps = next_poll(m, m->ps);
        if (m->ps == m->ts) {                        /* swept the whole range */
            m->sole_master = true;                   /* nobody else -> we hold the token */
            m->state = MSTP_S_IDLE;
            return;
        }
        act->kind = MSTP_ACT_SEND_FRAME;             /* poll the next address */
        act->frame_type = MSTP_FRAME_POLL_FOR_MASTER;
        act->dest = m->ps;
        return;
    }

    if (m->state == MSTP_S_PASS_TOKEN) {
        if (silence_ms <= T_USAGE_MS) return;        /* successor may still take it */
        m->token_count = 0;                          /* successor silent -> re-find one */
        m->ps = next_poll(m, m->ts);
        m->state = MSTP_S_POLL_FOR_MASTER;
        act->kind = MSTP_ACT_SEND_FRAME;
        act->frame_type = MSTP_FRAME_POLL_FOR_MASTER;
        act->dest = m->ps;
        return;
    }

    /* IDLE: claim the bus if no token has been seen for a long time. */
    if (silence_ms > T_NO_TOKEN_MS) {
        m->sole_master = true;
        m->ps = next_poll(m, m->ts);
        m->state = MSTP_S_POLL_FOR_MASTER;
        act->kind = MSTP_ACT_SEND_FRAME;
        act->frame_type = MSTP_FRAME_POLL_FOR_MASTER;
        act->dest = m->ps;
    }
}
