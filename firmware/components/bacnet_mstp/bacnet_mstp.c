/*
 * bacnet_mstp.c — BACnet MS/TP server over RS-485 (in-house stack).
 *
 * Status: datalink receive path is wired to the host-tested frame codec; the
 * MS/TP master state machine, NPDU/APDU service dispatch, and the object layer
 * are the remaining Phase-2 increments (marked TODO). All byte-level logic they
 * need — CRCs, frame encode/decode, APDU tag encode/decode — already lives in
 * the pure `bacnet` component and is unit-tested on the host.
 */
#include "bacnet_mstp.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "bacnet_mstp_frame.h"
#include "bacnet_tag.h"

#define TAG "bacnet_mstp"

/* Logical point <-> BACnet object (type, instance) binding (docs/BACNET.md).
 * Object types: Analog Input=0, Analog Value=2, Binary Input=3, Binary Value=5,
 * Device=8, Multi-state Value=19. */
typedef struct { uint16_t obj_type; uint32_t instance; fb_point_id_t point; bool writable; } bac_obj_t;
static const bac_obj_t OBJS[] = {
    {  0, 0, FB_PT_ROOM_TEMP,     false },  /* AI0  room temperature  */
    {  0, 1, FB_PT_HUMIDITY,      false },  /* AI1  humidity          */
    {  2, 0, FB_PT_OCC_HEAT_SP,   true  },  /* AV0  occ heat setpoint */
    {  2, 1, FB_PT_OCC_COOL_SP,   true  },  /* AV1  occ cool setpoint */
    {  2, 2, FB_PT_UNOCC_HEAT_SP, true  },  /* AV2                    */
    {  2, 3, FB_PT_UNOCC_COOL_SP, true  },  /* AV3                    */
    {  2, 4, FB_PT_DEADBAND,      true  },  /* AV4                    */
    { 19, 0, FB_PT_SYSTEM_MODE,   true  },  /* MSV0 system mode       */
    { 19, 1, FB_PT_FAN_SPEED,     true  },  /* MSV1 fan speed         */
    {  5, 0, FB_PT_OCCUPANCY,     true  },  /* BV0  occupancy         */
    {  3, 0, FB_PT_HEAT_CALL,     false },  /* BI0  heat call         */
    {  3, 1, FB_PT_COOL_CALL,     false },  /* BI1  cool call         */
    {  3, 2, FB_PT_FAN_STATUS,    false },  /* BI2  fan status        */
};
#define N_OBJS ((int)(sizeof(OBJS) / sizeof(OBJS[0])))

static bacnet_mstp_hooks_t s_hooks;
static bacnet_mstp_config_t s_cfg;
static TaskHandle_t s_task;

/* Resolve a (type,instance) to its logical point; returns NULL if not ours. */
static const bac_obj_t *find_obj(uint16_t type, uint32_t inst)
{
    for (int i = 0; i < N_OBJS; ++i)
        if (OBJS[i].obj_type == type && OBJS[i].instance == inst) return &OBJS[i];
    return NULL;
}

/* Read a present value for an object (used by the ReadProperty handler). */
static bool obj_present_value(const bac_obj_t *o, float *out)
{
    fb_point_t p; bool valid = false;
    s_hooks.snapshot(&p);
    *out = fb_get_pv(&p, o->point, &valid);
    return valid;
}

/* Apply a WriteProperty present value to g_state (clamped via fieldbus_map). */
static fb_write_result_t obj_write_value(const bac_obj_t *o, float v)
{
    fb_point_t p;
    s_hooks.snapshot(&p);
    fb_write_result_t r = fb_set_pv(&p, o->point, v);
    if (r == FB_W_OK) s_hooks.apply(&p);
    return r;
}

static void mstp_task(void *arg)
{
    (void)arg;
    uint8_t rx[512];
    size_t fill = 0;

    for (;;) {
        /* Collect bytes from the bus and try to frame them. The full MS/TP
         * master FSM (token passing, PFM/reply timing) replaces this simple
         * accumulate-and-decode loop in the next increment. */
        int got = rs485_read(rx + fill, sizeof(rx) - fill, 50);
        if (got > 0) fill += (size_t)got;

        size_t consumed = 0;
        while (fill - consumed >= MSTP_HEADER_LEN) {
            mstp_frame_t f;
            int r = mstp_frame_decode(rx + consumed, fill - consumed, &f);
            if (r == 0) break;                      /* need more bytes */
            if (r < 0) { consumed++; continue; }    /* resync past bad byte */
            /* TODO(phase2): feed f into the MS/TP master FSM; for data frames
             * addressed to us, parse NPDU+APDU and dispatch:
             *   - Who-Is            -> send I-Am (encode via bacnet_tag)
             *   - ReadProperty      -> obj_present_value() -> encode result
             *   - ReadPropertyMulti -> iterate OBJS
             *   - WriteProperty     -> decode value -> obj_write_value()
             * Responses are framed with mstp_frame_encode() + rs485_write(). */
            consumed += (size_t)r;
        }
        if (consumed) { memmove(rx, rx + consumed, fill - consumed); fill -= consumed; }
        if (fill == sizeof(rx)) fill = 0;           /* overflow guard */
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

    ESP_LOGI(TAG, "MS/TP server: dev=%lu mac=%u maxmaster=%u uart%d baud=%d (8N1)",
             (unsigned long)cfg->device_id, cfg->mac, cfg->max_master, cfg->uart_port, cfg->baud);
    ESP_LOGW(TAG, "datalink RX wired; master FSM + services + objects are TODO (Phase 2)");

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
