/*
 * test_fieldbus_map.c — host checks for the pure Modbus/BACnet mapping:
 * scaling, clamps, enum re-basing (Modbus 0-based vs BACnet 1-based multistate),
 * round-trips, and read-only enforcement. No hardware, no protocol stack.
 */
#include "fieldbus_map.h"

#include <stdio.h>
#include <math.h>

static int fails = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s\n", msg); fails++; } \
} while (0)

static int approx(float a, float b) { return fabsf(a - b) < 0.01f; }

static fb_point_t sample(void)
{
    fb_point_t p = {0};
    p.temp_c100 = 2345;          /* 23.45 C */
    p.humidity_pct100 = 4500;    /* 45.00 % */
    p.humidity_valid = true;
    p.fault = false;
    p.calling_heat = true; p.calling_cool = false; p.fan_on = true;
    p.fan_level = 2;
    p.occupied = true;
    p.fw_version = 0x0100;
    p.mode = 3;                  /* AUTO */
    p.heat_set_c100 = 2000;      /* 20.0 C */
    p.cool_set_c100 = 2600;      /* 26.0 C */
    p.unocc_heat_c100 = 1700;
    p.unocc_cool_c100 = 2900;
    p.fan_speed = 1;             /* LOW */
    p.deadband_c10 = 10;         /* 1.0 C */
    p.fahrenheit = false;
    p.occ_manual_home = true;
    p.occ_source = 0;
    return p;
}

int main(void)
{
    bool v;
    fb_point_t p = sample();

    /* ---- scaling helpers ---- */
    CHECK(fb_c100_to_d10(2345) == 235, "c100->d10 rounds 23.45->23.5");
    CHECK(fb_c100_to_d10(-55) == -6,   "c100->d10 rounds negative");
    CHECK(fb_d10_to_c100(235) == 2350, "d10->c100");

    /* ---- Modbus input registers ---- */
    CHECK(fb_mb_input_read(&p, 0, &v) == 235 && v, "IR0 temp 0.1C");
    CHECK(fb_mb_input_read(&p, 1, &v) == 450 && v, "IR1 humidity 0.1%");
    CHECK(fb_mb_input_read(&p, 2, &v) == 0x5 && v, "IR2 running = heat|fan");
    CHECK(fb_mb_input_read(&p, 3, &v) == 1 && v,   "IR3 occupied");
    CHECK(fb_mb_input_read(&p, 5, &v) == 2 && v,   "IR5 fan level");
    fb_mb_input_read(&p, 99, &v); CHECK(!v, "IR bad addr -> invalid");
    p.humidity_valid = false;
    CHECK(fb_mb_input_read(&p, 1, &v) == 0, "IR1 humidity 0 when invalid");
    p.humidity_valid = true;

    /* ---- Modbus holding read/write round-trip + clamp ---- */
    CHECK(fb_mb_holding_read(&p, 0, &v) == 3, "HR0 mode=AUTO");
    CHECK(fb_mb_holding_read(&p, 1, &v) == 200, "HR1 heat sp 20.0C");
    CHECK(fb_mb_holding_write(&p, 1, 215) == FB_W_OK && p.heat_set_c100 == 2150,
          "HR1 write 21.5C");
    CHECK(fb_mb_holding_write(&p, 1, 50) == FB_W_OK && p.heat_set_c100 == FB_HEAT_MIN_C100,
          "HR1 write clamps below min");
    CHECK(fb_mb_holding_write(&p, 2, 9000) == FB_W_OK && p.cool_set_c100 == FB_COOL_MAX_C100,
          "HR2 write clamps above max");
    CHECK(fb_mb_holding_write(&p, 0, 9) == FB_W_RANGE, "HR0 mode out of range rejected");
    CHECK(fb_mb_holding_write(&p, 5, 2) == FB_W_OK && p.fan_speed == 2, "HR5 fan speed");
    CHECK(fb_mb_holding_write(&p, 99, 0) == FB_W_BADADDR, "HR bad addr rejected");

    /* ---- Modbus discrete inputs ---- */
    CHECK(fb_mb_discrete_read(&p, 0, &v) == true && v, "DI0 heat call");
    CHECK(fb_mb_discrete_read(&p, 1, &v) == false && v, "DI1 no cool call");
    fb_mb_discrete_read(&p, 9, &v); CHECK(!v, "DI bad addr -> invalid");

    /* ---- BACnet present-values + 1-based multistate re-basing ---- */
    p = sample();
    CHECK(approx(fb_get_pv(&p, FB_PT_ROOM_TEMP, &v), 23.45f) && v, "PV room temp C");
    CHECK(approx(fb_get_pv(&p, FB_PT_OCC_COOL_SP, &v), 26.0f), "PV cool setpoint C");
    CHECK(approx(fb_get_pv(&p, FB_PT_DEADBAND, &v), 1.0f), "PV deadband C");
    CHECK(approx(fb_get_pv(&p, FB_PT_SYSTEM_MODE, &v), 4.0f), "PV mode AUTO -> MSV 4 (1-based)");
    CHECK(approx(fb_get_pv(&p, FB_PT_FAN_SPEED, &v), 2.0f), "PV fan LOW -> MSV 2 (1-based)");
    CHECK(approx(fb_get_pv(&p, FB_PT_HEAT_CALL, &v), 1.0f), "PV heat call active");

    CHECK(fb_set_pv(&p, FB_PT_SYSTEM_MODE, 2.0f) == FB_W_OK && p.mode == 1,
          "set MSV mode 2 -> HEAT(1)");
    CHECK(fb_set_pv(&p, FB_PT_FAN_SPEED, 4.0f) == FB_W_OK && p.fan_speed == 3,
          "set MSV fan 4 -> HIGH(3)");
    CHECK(fb_set_pv(&p, FB_PT_SYSTEM_MODE, 6.0f) == FB_W_RANGE, "set MSV mode 6 rejected");
    CHECK(fb_set_pv(&p, FB_PT_OCC_HEAT_SP, 100.0f) == FB_W_OK &&
          p.heat_set_c100 == FB_HEAT_MAX_C100, "set heat sp clamps high");
    CHECK(fb_set_pv(&p, FB_PT_ROOM_TEMP, 25.0f) == FB_W_READONLY, "AI room temp read-only");

    /* humidity PV marked invalid when sensor unavailable */
    p.humidity_valid = false;
    fb_get_pv(&p, FB_PT_HUMIDITY, &v);
    CHECK(!v, "PV humidity invalid when sensor unavailable");

    printf("ok  : modbus regs + bacnet PVs mapped, scaled, clamped, re-based\n");
    printf(fails ? "\n%d FAILURE(S)\n" : "\nALL FIELDBUS_MAP TESTS PASSED\n", fails);
    return fails ? 1 : 0;
}
