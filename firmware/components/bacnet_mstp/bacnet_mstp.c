/*
 * bacnet_mstp.c — BACnet MS/TP server (Master node) over RS-485 (SCAFFOLD).
 *
 * Integration point: vendor bacnet-stack and wire its object tables + MS/TP
 * datalink here. The datalink's RS-485 send/receive go through the `rs485`
 * component; the object Present_Value read/write handlers delegate to
 * fieldbus_map (fb_get_pv / fb_set_pv) over the hooks below.
 *
 * Object list: docs/BACNET.md. Services: Who-Is/I-Am, RP, RPM, WP, DCC, RD.
 */
#include "bacnet_mstp.h"
#include "esp_log.h"

#define TAG "bacnet_mstp"

static bacnet_mstp_hooks_t s_hooks;

int bacnet_mstp_start(const bacnet_mstp_config_t *cfg, const bacnet_mstp_hooks_t *hooks)
{
    if (!cfg || !hooks) return -1;
    s_hooks = *hooks;
    ESP_LOGI(TAG, "MS/TP master dev=%lu mac=%u maxmaster=%u uart%d baud=%d",
             (unsigned long)cfg->device_id, cfg->mac, cfg->max_master, cfg->uart_port, cfg->baud);
    /* TODO(impl), against bacnet-stack:
     *   - datalink: dlmstp_init(); provide RS-485 byte send/recv via rs485_* ;
     *     dlmstp_set_mac_address(cfg->mac); dlmstp_set_max_master(cfg->max_master);
     *     dlmstp_set_baud_rate(cfg->baud).
     *   - device object: Device_Set_Object_Instance_Number(cfg->device_id),
     *     Device_Set_Object_Name(...), set Vendor_Identifier (dev placeholder).
     *   - object tables: AI(0,1), AV(0..4), MSV(0,1), BV(0), BI(0..2). Each
     *     object's Present_Value read -> s_hooks.snapshot() + fb_get_pv();
     *     WriteProperty -> fb_set_pv() + s_hooks.apply().
     *   - service handlers: handler_who_is, handler_read_property,
     *     handler_read_property_multiple, handler_write_property,
     *     handler_device_communication_control, handler_reinitialize_device.
     *   - task: loop dlmstp_task() / tsm_timer + npdu_handler at MS/TP cadence.
     */
    (void)s_hooks;
    return 0;
}

void bacnet_mstp_stop(void)
{
    ESP_LOGI(TAG, "stopped");
}
