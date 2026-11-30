/*
 * fieldbus_map — pure mapping between the thermostat's state and the two
 * fieldbus representations: Modbus RTU registers and BACnet present-values.
 *
 * No ESP-IDF, no RTOS, no protocol-stack dependency: it takes a flat snapshot
 * of the thermostat's exposed data and converts to/from register values and
 * BACnet present-values, applying the scaling and the same clamps the UI uses.
 * This keeps the wire-format logic unit-testable on a host PC — the same split
 * that makes thermostat_core / sht4x testable.
 *
 * Register addresses and object instances are defined in docs/MODBUS.md and
 * docs/BACNET.md. Both protocols adapt the SAME fields, so a BMS sees identical
 * data whichever protocol is active.
 */
#ifndef FIELDBUS_MAP_H
#define FIELDBUS_MAP_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Setpoint hard limits (0.01 C), matching the UI / control clamps. */
#define FB_HEAT_MIN_C100 700
#define FB_HEAT_MAX_C100 3000
#define FB_COOL_MIN_C100 1600
#define FB_COOL_MAX_C100 3200

/* Flat snapshot of everything the fieldbus exposes. The app fills it from
 * g_state before a read, and applies accepted writes back into g_state. */
typedef struct {
    /* live, read-only */
    int  temp_c100;         /* room temperature, 0.01 C          */
    int  humidity_pct100;   /* relative humidity, 0.01 %RH       */
    bool humidity_valid;
    bool fault;             /* sensor fault                      */
    bool calling_heat;
    bool calling_cool;
    bool fan_on;
    int  fan_level;         /* active fan level 0..3             */
    bool occupied;          /* resolved Home(true)/Away(false)   */
    uint16_t fw_version;    /* BCD, e.g. 0x0100 = v1.0           */

    /* read/write setpoints + config */
    int  mode;              /* thermo_mode_t: 0 Off,1 Heat,2 Cool,3 Auto,4 Fan */
    int  heat_set_c100;     /* occupied heating setpoint, 0.01 C */
    int  cool_set_c100;     /* occupied cooling setpoint, 0.01 C */
    int  unocc_heat_c100;
    int  unocc_cool_c100;
    int  fan_speed;         /* thermo_fan_speed_t 0 Auto..3 High */
    int  deadband_c10;      /* hysteresis, 0.1 C units           */
    bool fahrenheit;        /* display units                     */
    bool occ_manual_home;   /* manual Home(true)/Away(false)     */
    int  occ_source;        /* 0 manual, 1 sensor                */
} fb_point_t;

/* Result of a write (Modbus exception / BACnet error map onto these). */
typedef enum {
    FB_W_OK = 0,
    FB_W_BADADDR,   /* no such register / object            */
    FB_W_RANGE,     /* value out of range (after clamp attempt rejected) */
    FB_W_READONLY,  /* target is read-only                  */
} fb_write_result_t;

/* ---- Modbus RTU register map (see docs/MODBUS.md) ------------------------ */

#define FB_MB_INPUT_COUNT    7   /* FC04 input registers  (addr 0..6)  */
#define FB_MB_HOLDING_COUNT 10   /* FC03/06/16 holding    (addr 0..9)  */
#define FB_MB_DISCRETE_COUNT 4   /* FC02 discrete inputs  (addr 0..3)  */

/* Read one input register (FC04). *valid=false for an out-of-range addr. */
uint16_t fb_mb_input_read(const fb_point_t *p, uint16_t addr, bool *valid);

/* Read one holding register (FC03). *valid=false for an out-of-range addr. */
uint16_t fb_mb_holding_read(const fb_point_t *p, uint16_t addr, bool *valid);

/* Apply a holding-register write (FC06/16), clamping to limits. Mutates *p. */
fb_write_result_t fb_mb_holding_write(fb_point_t *p, uint16_t addr, uint16_t val);

/* Read one discrete input (FC02). *valid=false for an out-of-range addr. */
bool fb_mb_discrete_read(const fb_point_t *p, uint16_t addr, bool *valid);

/* ---- BACnet present-value map (see docs/BACNET.md) ----------------------- */

/* Logical points, protocol-neutral; the BACnet layer binds these to object
 * (type,instance) pairs. Multistate present-values are 1-based per BACnet. */
typedef enum {
    FB_PT_ROOM_TEMP = 0,    /* AI 0, degrees-C           (R)  */
    FB_PT_HUMIDITY,         /* AI 1, percent             (R)  */
    FB_PT_OCC_HEAT_SP,      /* AV 0, degrees-C           (RW) */
    FB_PT_OCC_COOL_SP,      /* AV 1, degrees-C           (RW) */
    FB_PT_UNOCC_HEAT_SP,    /* AV 2, degrees-C           (RW) */
    FB_PT_UNOCC_COOL_SP,    /* AV 3, degrees-C           (RW) */
    FB_PT_DEADBAND,         /* AV 4, degrees-C           (RW) */
    FB_PT_SYSTEM_MODE,      /* MSV 0, 1..5 Off/Heat/Cool/Auto/Fan (RW) */
    FB_PT_FAN_SPEED,        /* MSV 1, 1..4 Auto/Low/Med/High      (RW) */
    FB_PT_OCCUPANCY,        /* BV 0, active=Home         (RW) */
    FB_PT_HEAT_CALL,        /* BI 0, active=calling      (R)  */
    FB_PT_COOL_CALL,        /* BI 1                      (R)  */
    FB_PT_FAN_STATUS,       /* BI 2                      (R)  */
    FB_PT_COUNT,
} fb_point_id_t;

/* Present-value as a BACnet-style float (°C, %, or the enum ordinal). */
float fb_get_pv(const fb_point_t *p, fb_point_id_t id, bool *valid);

/* Write a present-value (WriteProperty), clamping to limits. Mutates *p. */
fb_write_result_t fb_set_pv(fb_point_t *p, fb_point_id_t id, float value);

/* ---- scaling helpers (shared) -------------------------------------------- */

int16_t fb_c100_to_d10(int c100);   /* 0.01 C -> signed 0.1 C (rounded) */
int     fb_d10_to_c100(int16_t d10);/* 0.1 C -> 0.01 C                  */

#ifdef __cplusplus
}
#endif

#endif /* FIELDBUS_MAP_H */
