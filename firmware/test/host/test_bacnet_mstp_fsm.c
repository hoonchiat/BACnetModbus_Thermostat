/*
 * test_bacnet_mstp_fsm.c — MS/TP master-node FSM: frame handling (token/PFM/
 * successor/answer) and the state-aware silence/timeout behaviour (usage
 * timeout re-poll, successor-lost re-poll, no-token bootstrap, sole-master sweep).
 */
#include "bacnet_mstp_fsm.h"
#include <stdio.h>

static int fails = 0;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } } while (0)

static mstp_frame_t ctl(uint8_t type, uint8_t dest, uint8_t src)
{
    mstp_frame_t f = { type, dest, src, NULL, 0 };
    return f;
}

int main(void)
{
    mstp_master_t m;
    mstp_action_t a;

    /* ---- frame handling ---- */
    mstp_master_init(&m, 5, 127);
    CHECK(m.state == MSTP_S_IDLE && m.ns == 5, "init: idle, successor unknown");

    mstp_frame_t f = ctl(MSTP_FRAME_POLL_FOR_MASTER, 5, 3);
    mstp_master_rx(&m, &f, &a);
    CHECK(a.kind == MSTP_ACT_SEND_FRAME &&
          a.frame_type == MSTP_FRAME_REPLY_TO_POLL_FOR_MASTER && a.dest == 3,
          "answer Poll-For-Master");

    f = ctl(MSTP_FRAME_TOKEN, 5, 3);
    mstp_master_rx(&m, &f, &a);
    CHECK(a.frame_type == MSTP_FRAME_POLL_FOR_MASTER && a.dest == 6 &&
          m.state == MSTP_S_POLL_FOR_MASTER, "token w/o successor -> PFM to ts+1");

    f = ctl(MSTP_FRAME_REPLY_TO_POLL_FOR_MASTER, 5, 7);
    mstp_master_rx(&m, &f, &a);
    CHECK(m.ns == 7 && a.frame_type == MSTP_FRAME_TOKEN && a.dest == 7,
          "discover successor (7), pass token");

    f = ctl(MSTP_FRAME_TOKEN, 5, 7);
    mstp_master_rx(&m, &f, &a);
    CHECK(a.frame_type == MSTP_FRAME_TOKEN && a.dest == 7, "token -> pass to successor");

    uint8_t data[3] = { 1, 2, 3 };
    mstp_frame_t der = { MSTP_FRAME_BACNET_DATA_EXPECTING_REPLY, 5, 9, data, 3 };
    mstp_master_rx(&m, &der, &a);
    CHECK(a.kind == MSTP_ACT_ANSWER_REQUEST && a.dest == 9 && a.req_len == 3, "answer DER");

    mstp_frame_t who = { MSTP_FRAME_BACNET_DATA_NOT_EXPECTING_REPLY, MSTP_BROADCAST, 9, data, 3 };
    mstp_master_rx(&m, &who, &a);
    CHECK(a.kind == MSTP_ACT_ANSWER_REQUEST && a.dest == MSTP_BROADCAST, "answer broadcast (Who-Is)");

    f = ctl(MSTP_FRAME_TOKEN, 8, 7);
    mstp_master_rx(&m, &f, &a);
    CHECK(a.kind == MSTP_ACT_NONE && !m.sole_master, "frame to other station ignored");

    /* ---- silence / timing ---- */
    mstp_master_init(&m, 5, 127);
    mstp_master_silence(&m, 100, &a);
    CHECK(a.kind == MSTP_ACT_NONE && m.state == MSTP_S_IDLE, "idle short silence -> none");

    mstp_master_silence(&m, 600, &a);
    CHECK(a.kind == MSTP_ACT_SEND_FRAME && a.frame_type == MSTP_FRAME_POLL_FOR_MASTER &&
          m.sole_master && m.state == MSTP_S_POLL_FOR_MASTER, "no token -> claim bus + PFM");

    uint8_t prev = m.ps;
    mstp_master_silence(&m, 30, &a);
    CHECK(a.kind == MSTP_ACT_SEND_FRAME && a.frame_type == MSTP_FRAME_POLL_FOR_MASTER &&
          m.ps == (uint8_t)((prev + 1) % 128), "PFM usage timeout -> poll next address");

    mstp_master_init(&m, 5, 127);
    m.ns = 7; m.state = MSTP_S_PASS_TOKEN;
    mstp_master_silence(&m, 30, &a);
    CHECK(a.kind == MSTP_ACT_SEND_FRAME && a.frame_type == MSTP_FRAME_POLL_FOR_MASTER &&
          m.state == MSTP_S_POLL_FOR_MASTER, "successor silent -> re-poll");

    /* sweep the whole (small) range with no replies -> become sole master */
    mstp_master_init(&m, 0, 2);          /* addresses 0,1,2 */
    m.state = MSTP_S_POLL_FOR_MASTER; m.ps = 2;
    mstp_master_silence(&m, 30, &a);     /* next_poll(2) wraps to ts=0 */
    CHECK(a.kind == MSTP_ACT_NONE && m.sole_master && m.state == MSTP_S_IDLE,
          "PFM sweep complete -> sole master");

    printf("ok  : MS/TP master FSM — frames + timing (usage/no-token/sweep)\n");
    printf(fails ? "\n%d FAILURE(S)\n" : "\nALL BACNET_MSTP_FSM TESTS PASSED\n", fails);
    return fails ? 1 : 0;
}
