/*
 * bacnet_mstp.c — BACnet MS/TP server over RS-485 (in-house stack).
 *
 * The datalink RX path assembles frames with the host-tested MS/TP frame codec,
 * and data frames addressed to us are dispatched through the host-tested APDU
 * handler (Who-Is/ReadProperty/WriteProperty), with object access backed by the
 * pure fieldbus_map. The MS/TP master-node state machine (token passing, reply
 * timing) is the remaining Phase-2 increment — see TODO in the RX loop; it will
 * govern *when* replies are emitted. The content of those replies is already
 * produced here and unit-tested.
 */
#include "bacnet_mstp.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <string.h>

#include "bacnet_mstp_frame.h"
#include "bacnet_apdu.h"

#define TAG "bacnet_mstp"

/* Object table: (BACnet type, instance) -> fieldbus_map point, name, writable.
 * Types: Analog Input=0, Analog Value=2, Binary Input=3, Binary Value=5,
 * Multi-state Value=19 (docs/BACNET.md). */
typedef struct { uint16_t type; uint32_t inst; fb_point_id_t point; bool writable; const char *name; } bac_obj_t;
static const bac_obj_t OBJS[] = {
    {  0, 0, FB_PT_ROOM_TEMP,     false, "ROOM TEMP"       },
    {  0, 1, FB_PT_HUMIDITY,      false, "HUMIDITY"        },
    {  2, 0, FB_PT_OCC_HEAT_SP,   true,  "OCC HEAT SP"     },
    {  2, 1, FB_PT_OCC_COOL_SP,   true,  "OCC COOL SP"     },
    {  2, 2, FB_PT_UNOCC_HEAT_SP, true,  "UNOCC HEAT SP"   },
    {  2, 3, FB_PT_UNOCC_COOL_SP, true,  "UNOCC COOL SP"   },
    {  2, 4, FB_PT_DEADBAND,      true,  "DEADBAND"        },
    { 19, 0, FB_PT_SYSTEM_MODE,   true,  "SYSTEM MODE"     },
    { 19, 1, FB_PT_FAN_SPEED,     true,  "FAN SPEED"       },
    {  5, 0, FB_PT_OCCUPANCY,     true,  "OCCUPANCY"       },
    {  3, 0, FB_PT_HEAT_CALL,     false, "HEAT CALL"       },
    {  3, 1, FB_PT_COOL_CALL,     false, "COOL CALL"       },
    {  3, 2, FB_PT_FAN_STATUS,    false, "FAN STATUS"      },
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
static bool io_info(uint16_t t, uint32_t i, const char **name, bool *writable)
{
    const bac_obj_t *o = find_obj(t, i);
    if (!o) return false;
    if (name) *name = o->name;
    if (writable) *writable = o->writable;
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
    if (!o) return 2;                                   /* write-access-denied */
    fb_point_t p; s_hooks.snapshot(&p);
    fb_write_result_t r = fb_set_pv(&p, o->point, v);
    if (r == FB_W_OK) { s_hooks.apply(&p); return 0; }
    if (r == FB_W_RANGE) return 1;
    return 2;                                           /* readonly / bad object */
}
static const bacnet_object_io_t IO = { io_info, io_get, io_set };

static void mstp_task(void *arg)
{
    (void)arg;
    bacnet_device_info_t dev = {
        .device_instance = s_cfg.device_id,
        .device_name = "BACnet/Modbus Thermostat",
        .vendor_id = 0,            /* dev placeholder — see docs/BACNET.md */
        .max_apdu = 480,
    };
    uint8_t rx[512];
    size_t fill = 0;

    for (;;) {
        int got = rs485_read(rx + fill, sizeof(rx) - fill, 50);
        if (got > 0) fill += (size_t)got;

        size_t consumed = 0;
        while (fill - consumed >= MSTP_HEADER_LEN) {
            mstp_frame_t f;
            int r = mstp_frame_decode(rx + consumed, fill - consumed, &f);
            if (r == 0) break;                          /* need more bytes */
            if (r < 0) { consumed++; continue; }        /* resync past bad byte */
            consumed += (size_t)r;

            bool for_us = (f.destination == s_cfg.mac || f.destination == MSTP_BROADCAST);
            bool is_data = (f.frame_type == MSTP_FRAME_BACNET_DATA_EXPECTING_REPLY ||
                            f.frame_type == MSTP_FRAME_BACNET_DATA_NOT_EXPECTING_REPLY);
            if (for_us && is_data && f.data_len) {
                uint8_t resp[480];
                int rn = bacnet_apdu_process(f.data, f.data_len, &dev, &IO, resp, sizeof resp);
                if (rn > 0) {
                    /* TODO(phase2): the MS/TP master FSM governs reply timing
                     * (ReplyToPFM / token window). For now emit the response as
                     * a data frame to the requester (or broadcast for I-Am). */
                    uint8_t reply_dest = (f.destination == MSTP_BROADCAST)
                                         ? MSTP_BROADCAST : f.source;
                    uint8_t fr[520];
                    int fl = mstp_frame_encode(fr, sizeof fr,
                                 MSTP_FRAME_BACNET_DATA_NOT_EXPECTING_REPLY,
                                 reply_dest, s_cfg.mac, resp, (uint16_t)rn);
                    if (fl > 0) rs485_write(fr, (size_t)fl);
                }
            }
        }
        if (consumed) { memmove(rx, rx + consumed, fill - consumed); fill -= consumed; }
        if (fill == sizeof(rx)) fill = 0;               /* overflow guard */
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
    ESP_LOGW(TAG, "APDU dispatch active; MS/TP master FSM (token/reply timing) is TODO");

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
