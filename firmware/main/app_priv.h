/*
 * app_priv.h — shared application state, events, and cross-module declarations.
 * Included by app_main / app_fieldbus / app_control / app_nvs.
 *
 * Fieldbus variant: the northbound interface is RS-485 (BACnet MS/TP server or
 * Modbus RTU slave), selected at runtime. There is no Matter/Thread here.
 */
#ifndef APP_PRIV_H
#define APP_PRIV_H

#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "thermostat_core.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Fieldbus protocol selection (persisted). */
typedef enum {
    FB_PROTO_OFF    = 0,
    FB_PROTO_MODBUS = 1,
    FB_PROTO_BACNET = 2,
} fb_protocol_t;

/* ---- persisted user configuration (NVS namespace "thermo_cfg") ------------ */
typedef struct {
    int  mode;              /* thermo_mode_t                     */
    int  heat_set_c100;     /* 0.01 C                            */
    int  cool_set_c100;     /* 0.01 C                            */
    int  deadband_c10;      /* 0.1 C units                       */
    int  offset_c100;       /* calibration, 0.01 C               */
    bool fahrenheit;        /* display units                     */
    int  min_off_s;
    int  min_on_s;
    int  hp_reversing;      /* thermo_hp_mode_t                  */
    int  brightness;        /* 0..255                            */
    int  lang;              /* lang_t: 0=EN,1=FR,2=ES,3=DE       */
    int  fan_speed;         /* thermo_fan_speed_t: 0=auto,1=low,2=med,3=high */
    int  occ_source;        /* occ_source_t: 0=manual, 1=sensor  */
    bool occ_manual_home;   /* manual Home(true)/Away(false) pref */
    int  unocc_heat_c100;   /* unoccupied heating setpoint, 0.01 C */
    int  unocc_cool_c100;   /* unoccupied cooling setpoint, 0.01 C */

    /* ---- fieldbus (RS-485) ---- */
    int  fb_protocol;       /* fb_protocol_t: 0=off,1=modbus,2=bacnet */
    int  fb_baud;           /* 9600..115200                      */
    int  fb_parity;         /* Modbus: 0=N,1=Odd,2=Even          */
    int  fb_stop;           /* Modbus: 1 or 2                    */
    int  mb_addr;           /* Modbus slave address 1..247       */
    int  bac_dev_id;        /* BACnet device instance 0..4194302 */
    int  bac_mac;           /* BACnet MS/TP MAC 0..127           */
    int  bac_max_master;    /* BACnet Max_Master 1..127          */
} app_config_t;

/* Occupancy source. */
typedef enum { OCC_SRC_MANUAL = 0, OCC_SRC_SENSOR = 1 } occ_source_t;

/* ---- live application state (single source of truth) ---------------------- */
typedef struct {
    app_config_t cfg;

    int  temp_c100;         /* measured room temp, 0.01 C        */
    int  humidity_pct100;   /* relative humidity, 0.01 % (SHT40) */
    bool humidity_valid;    /* humidity available (SHT40, no fault) */
    bool fault;             /* sensor fault                      */

    bool calling_heat;
    bool calling_cool;
    bool fan_on;
    bool occupied;          /* resolved live Home(true)/Away(false) */

    bool bus_online;        /* fieldbus active (poll/token seen recently) */
    int  thread_rssi;       /* unused on the fieldbus variant (kept for UI model) */

    int  screen;            /* ui_screen_t                       */
    int  active_setpoint;   /* 0 = heat, 1 = cool                */
    int  menu_index;        /* highlighted settings-menu row     */
} app_state_t;

/* ---- inter-task events ---------------------------------------------------- */
typedef enum {
    EVT_ENCODER_DELTA = 0,  /* value = signed detents            */
    EVT_BTN_MODE_SHORT,     /* dedicated push button, short      */
    EVT_BTN_MENU_LONG,      /* dedicated push button, long       */
    EVT_BTN_FAN_SHORT,      /* dedicated fan-speed button, short */
    EVT_ENC_SW_SHORT,       /* encoder switch, short             */
    EVT_ENC_SW_LONG,        /* encoder switch, long              */
    EVT_RESET_LONG,         /* BOOT button long → factory reset  */
} app_event_type_t;

typedef struct {
    app_event_type_t type;
    int32_t          value;
} app_event_t;

/* ---- globals -------------------------------------------------------------- */
extern app_state_t     g_state;
extern QueueHandle_t   g_event_q;   /* app_event_t */
extern SemaphoreHandle_t g_state_mtx;

static inline void app_lock(void)   { xSemaphoreTake(g_state_mtx, portMAX_DELAY); }
static inline void app_unlock(void) { xSemaphoreGive(g_state_mtx); }

/* Post an event from any context (drivers, timers). */
void app_post_event(app_event_type_t type, int32_t value);

/* ---- module entry points -------------------------------------------------- */
void app_config_defaults(app_config_t *cfg);
int  app_nvs_load(app_config_t *cfg);      /* fills defaults if missing */
int  app_nvs_save(const app_config_t *cfg);
void app_nvs_erase(void);                  /* factory reset             */

/* Fieldbus (RS-485): reads the selected protocol + params from g_state and
 * starts the matching stack (Modbus RTU slave or BACnet MS/TP server). */
void app_fieldbus_start(void);
void app_fieldbus_notify(void);            /* local state changed (COV hint) */
void app_fieldbus_factory_reset(void);     /* clear saved config + reboot    */

void app_control_start(void);              /* sensor + control + ui tasks */

#ifdef __cplusplus
}
#endif

#endif /* APP_PRIV_H */
