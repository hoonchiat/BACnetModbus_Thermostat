/*
 * test_bacnet_mstp_fsm.c — MS/TP master-node FSM transitions: answer PFM,
 * receive/pass token, discover a successor, answer data requests, and claim
 * the bus on silence.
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
    mstp_master_init(&m, 5, 127);
    CHECK(m.state == MSTP_S_IDLE && m.ns == 5, "init: idle, successor unknown");

    mstp_frame_t f = ctl(MSTP_FRAME_POLL_FOR_MASTER, 5, 3);
    mstp_master_rx(&m, &f, &a);
    CHECK(a.kind == MSTP_ACT_SEND_FRAME &&
          a.frame_type == MSTP_FRAME_REPLY_TO_POLL_FOR_MASTER && a.dest == 3,
          "answer Poll-For-Master");

    f = ctl(MSTP_FRAME_TOKEN, 5, 3);
    mstp_master_rx(&m, &f, &a);
    CHECK(a.kind == MSTP_ACT_SEND_FRAME && a.frame_type == MSTP_FRAME_POLL_FOR_MASTER &&
          a.dest == 6 && m.state == MSTP_S_POLL_FOR_MASTER,
          "token w/o successor -> Poll-For-Master to ts+1");

    f = ctl(MSTP_FRAME_REPLY_TO_POLL_FOR_MASTER, 5, 7);
    mstp_master_rx(&m, &f, &a);
    CHECK(m.ns == 7 && a.kind == MSTP_ACT_SEND_FRAME &&
          a.frame_type == MSTP_FRAME_TOKEN && a.dest == 7,
          "discover successor (7), pass token to it");

    f = ctl(MSTP_FRAME_TOKEN, 5, 7);
    mstp_master_rx(&m, &f, &a);
    CHECK(a.kind == MSTP_ACT_SEND_FRAME && a.frame_type == MSTP_FRAME_TOKEN && a.dest == 7,
          "token with known successor -> pass to successor");

    uint8_t data[3] = { 1, 2, 3 };
    mstp_frame_t der = { MSTP_FRAME_BACNET_DATA_EXPECTING_REPLY, 5, 9, data, 3 };
    mstp_master_rx(&m, &der, &a);
    CHECK(a.kind == MSTP_ACT_ANSWER_REQUEST && a.dest == 9 && a.req == data && a.req_len == 3,
          "data-expecting-reply -> answer the requester");

    mstp_frame_t who = { MSTP_FRAME_BACNET_DATA_NOT_EXPECTING_REPLY, MSTP_BROADCAST, 9, data, 3 };
    mstp_master_rx(&m, &who, &a);
    CHECK(a.kind == MSTP_ACT_ANSWER_REQUEST && a.dest == MSTP_BROADCAST,
          "broadcast data (Who-Is) -> answer broadcast");

    f = ctl(MSTP_FRAME_TOKEN, 8, 7);     /* token between other stations */
    mstp_master_rx(&m, &f, &a);
    CHECK(a.kind == MSTP_ACT_NONE && !m.sole_master, "frame to other station ignored");

    mstp_master_silence(&m, 600, &a);
    CHECK(a.kind == MSTP_ACT_SEND_FRAME && a.frame_type == MSTP_FRAME_POLL_FOR_MASTER &&
          m.sole_master, "no token for >500ms -> claim bus, Poll-For-Master");
    mstp_master_silence(&m, 100, &a);
    CHECK(a.kind == MSTP_ACT_NONE, "silence under threshold -> no action");

    printf("ok  : MS/TP master FSM — token/PFM/successor/answer/bootstrap\n");
    printf(fails ? "\n%d FAILURE(S)\n" : "\nALL BACNET_MSTP_FSM TESTS PASSED\n", fails);
    return fails ? 1 : 0;
}
