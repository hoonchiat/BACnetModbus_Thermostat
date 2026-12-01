/*
 * bacnet_mstp.c — BACnet MS/TP server over RS-485 (in-house stack).
 *
 * rs485 bytes -> bacnet_mstp_frame decode -> bacnet_mstp_fsm (master node) ->
 * actions. Control frames are emitted directly; data requests addressed to us
 * go to bacnet_apdu (Who-Is / RP / RPM / WP / DCC / RD, Protocol_Revision 23),
 * whose object accessors read/write g_state through fieldbus_map. The runtime
 * holds DeviceCommunicationControl state and the ReinitializeDevice restart
 * request; FSM silence timing is injected from esp_timer.
 */
#include "bacnet_mstp.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_system.h"
#include <string.h>

#include "bacnet_mstp_frame.h"
#include "bacnet_mstp_fsm.h"
#include "bacnet_apdu.h"

#define TAG "bacnet_mstp"

/* BACnet engineering units. */
#define UNIT_DEG_C   62
#define UNIT_PERCENT 98
#define UNIT_NONE    95

typedef struct {
    uint16_t type; uint32_t inst; fb_point_id_t point;
    bool writable; const char *name; uint16_t units; uint16_t num_states;
} bac_obj_t;
static const bac_obj_t OBJS[] = {
    {  0, 0, FB_PT_ROOM_TEMP,     false, "ROOM TEMP",     UNIT_DEG_C,   0 },
    {  0, 1, FB_PT_HUMIDITY,      false, "HUMIDITY",      UNIT_PERCENT, 0 },
    {  2, 0, FB_PT_OCC_HEAT_SP,   true,  "OCC HEAT SP",   UNIT_DEG_C,   0 },
    {  2, 1, FB_PT_OCC_COOL_SP,   true,  "OCC COOL SP",   UNIT_DEG_C,   0 },
    {  2, 2, FB_PT_UNOCC_HEAT_SP, true,  "UNOCC HEAT SP", UNIT_DEG_C,   0 },
    {  2, 3, FB_PT_UNOCC_COOL_SP, true,  "UNOCC COOL SP", UNIT_DEG_C,   0 },
    {  2, 4, FB_PT_DEADBAND,      true,  "DEADBAND",      UNIT_DEG_C,   0 },
    { 19, 0, FB_PT_SYSTEM_MODE,   true,  "SYSTEM MODE",   UNIT_NONE,    5 },
    { 19, 1, FB_PT_FAN_SPEED,     true,  "FAN SPEED",     UNIT_NONE,    4 },
    {  5, 0, FB_PT_OCCUPANCY,     true,  "OCCUPANCY",     UNIT_NONE,    0 },
    {  3, 0, FB_PT_HEAT_CALL,     false, "HEAT CALL",     UNIT_NONE,    0 },
    {  3, 1, FB_PT_COOL_CALL,     false, "COOL CALL",     UNIT_NONE,    0 },
    {  3, 2, FB_PT_FAN_STATUS,    false, "FAN STATUS",    UNIT_NONE,    0 },
};
#define N_OBJS ((int)(sizeof(OBJS) / sizeof(OBJS[0])))

static bacnet_mstp_config_t s_cfg;
static bacnet_mstp_hooks_t  s_hooks;
static TaskHandle_t s_task;

static const bac_obj_t *find_obj(uint16_t t, uint32_t i)
{
    for (int k = 0; k < N_OBJS; ++k)
        if (OBJS[k].type == t && OBJS[k].inst == i) return &OBJS[k];
    return NULL;
}

/* ---- bacnet_apdu object accessors, backed by fieldbus_map via the hooks ---- */
static uint32_t io_count(void) { return (uint32_t)N_OBJS; }
static bool io_at(uint32_t idx, uint16_t *type, uint32_t *inst)
{
    if (idx >= (uint32_t)N_OBJS) return false;
    *type = OBJS[idx].type; *inst = OBJS[idx].inst; return true;
}
static bool io_info(uint16_t t, uint32_t i, const char **name, bool *writable,
                    uint16_t *units, uint16_t *num_states)
{
    const bac_obj_t *o = find_obj(t, i);
    if (!o) return false;
    if (name) *name = o->name;
    if (writable) *writable = o->writable;
    if (units) *units = o->units;
    if (num_states) *num_states = o->num_states;
    return true;
}
static float io_get(uint16_t t, uint32_t i, bool *valid)
{
    const bac_obj_t *o = find_obj(t, i);
    if (!o) { if (valid) *valid = false; return 0.0f; }
    fb_point_t p; s_hooks.snapshot(&p);
    return fb_get_pv(&p, o->point, valid);
}
static int io_set(uint16_t t, uint32_t i, float v)
{
    const bac_obj_t *o = find_obj(t, i);
    if (!o) return 2;
    fb_point_t p; s_hooks.snapshot(&p);
    fb_write_result_t r = fb_set_pv(&p, o->point, v);
    if (r == FB_W_OK) { s_hooks.apply(&p); return 0; }
    if (r == FB_W_RANGE) return 1;
    return 2;
}
static const bacnet_object_io_t IO = { io_count, io_at, io_info, io_get, io_set };

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static void do_action(const mstp_master_t *fsm, const mstp_action_t *a,
                      const bacnet_device_info_t *dev, bacnet_runtime_t *rt)
{
    uint8_t fr[520];
    if (a->kind == MSTP_ACT_SEND_FRAME) {
        int fl = mstp_frame_encode(fr, sizeof fr, a->frame_type, a->dest, fsm->ts, NULL, 0);
        if (fl > 0) rs485_write(fr, (size_t)fl);
    } else if (a->kind == MSTP_ACT_ANSWER_REQUEST && a->req_len) {
        uint8_t resp[480];
        int rn = bacnet_apdu_process(a->req, a->req_len, dev, &IO, rt, resp, sizeof resp);
        if (rn > 0) {
            int fl = mstp_frame_encode(fr, sizeof fr,
                         MSTP_FRAME_BACNET_DATA_NOT_EXPECTING_REPLY,
                         a->dest, fsm->ts, resp, (uint16_t)rn);
            if (fl > 0) rs485_write(fr, (size_t)fl);
        }
    }
}

static void mstp_task(void *arg)
{
    (void)arg;
    bacnet_device_info_t dev = {
        .device_instance = s_cfg.device_id,
        .device_name = "BACnet/Modbus Thermostat",
        .vendor_id = 0,            /* dev placeholder — see docs/BACNET.md */
        .max_apdu = 480,
    };
    bacnet_runtime_t rt = {0};
    mstp_master_t fsm;
    mstp_master_init(&fsm, s_cfg.mac, s_cfg.max_master);

    uint8_t rx[512];
    size_t fill = 0;
    int64_t last_activity = now_ms();
    int64_t last_sec = last_activity;

    for (;;) {
        int got = rs485_read(rx + fill, sizeof(rx) - fill, 50);
        if (got > 0) fill += (size_t)got;

        size_t consumed = 0;
        bool saw_frame = false;
        while (fill - consumed >= MSTP_HEADER_LEN) {
            mstp_frame_t f;
            int r = mstp_frame_decode(rx + consumed, fill - consumed, &f);
            if (r == 0) break;
            if (r < 0) { consumed++; continue; }
            consumed += (size_t)r;
            saw_frame = true;
            mstp_action_t act;
            mstp_master_rx(&fsm, &f, &act);
            do_action(&fsm, &act, &dev, &rt);
            if (rt.reinit_request) {           /* ReinitializeDevice cold/warm */
                ESP_LOGW(TAG, "ReinitializeDevice -> restart");
                vTaskDelay(pdMS_TO_TICKS(50)); /* let the SimpleACK flush */
                esp_restart();
            }
        }
        if (consumed) { memmove(rx, rx + consumed, fill - consumed); fill -= consumed; }
        if (fill == sizeof(rx)) fill = 0;

        int64_t t = now_ms();
        /* DeviceCommunicationControl timed re-enable */
        if (rt.comms_state != BACNET_COMMS_ENABLED && rt.comms_timer_s && t - last_sec >= 1000) {
            last_sec = t;
            if (--rt.comms_timer_s == 0) {
                rt.comms_state = BACNET_COMMS_ENABLED;
                ESP_LOGI(TAG, "communication re-enabled (timer expired)");
            }
        }
        if (saw_frame) {
            last_activity = t;
        } else {
            mstp_action_t act;
            mstp_master_silence(&fsm, (uint32_t)(t - last_activity), &act);
            if (act.kind != MSTP_ACT_NONE) { do_action(&fsm, &act, &dev, &rt); last_activity = t; }
        }
    }
}

int bacnet_mstp_start(const bacnet_mstp_config_t *cfg, const bacnet_mstp_hooks_t *hooks)
{
    if (!cfg || !hooks || !hooks->snapshot || !hooks->apply) return -1;
    s_cfg = *cfg;
    s_hooks = *hooks;

    rs485_config_t rc = {
        .uart_port = cfg->uart_port,
        .tx_gpio = cfg->tx_gpio, .rx_gpio = cfg->rx_gpio, .de_gpio = cfg->de_gpio,
        .baud = cfg->baud, .data_bits = 8, .parity = RS485_PARITY_NONE, .stop_bits = 1,
    };
    if (rs485_init(&rc) != 0) { ESP_LOGE(TAG, "rs485 init failed"); return -1; }

    ESP_LOGI(TAG, "MS/TP server (Rev 23): dev=%lu mac=%u uart%d baud=%d (8N1)",
             (unsigned long)cfg->device_id, cfg->mac, cfg->uart_port, cfg->baud);

    if (xTaskCreate(mstp_task, "bacnet_mstp", 4096, NULL, 7, &s_task) != pdPASS)
        return -1;
    return 0;
}

void bacnet_mstp_stop(void)
{
    if (s_task) { vTaskDelete(s_task); s_task = NULL; }
    rs485_deinit();
    ESP_LOGI(TAG, "stopped");
}
