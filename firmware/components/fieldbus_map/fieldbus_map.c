/*
 * fieldbus_map.c — pure Modbus-register / BACnet-present-value conversions.
 * See fieldbus_map.h and docs/MODBUS.md, docs/BACNET.md.
 */
#include "fieldbus_map.h"

static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

int16_t fb_c100_to_d10(int c100)
{
    return (int16_t)((c100 + (c100 >= 0 ? 5 : -5)) / 10);
}
int fb_d10_to_c100(int16_t d10) { return (int)d10 * 10; }

static uint16_t running_state_bits(const fb_point_t *p)
{
    return (uint16_t)((p->calling_heat ? 0x1 : 0) |
                      (p->calling_cool ? 0x2 : 0) |
                      (p->fan_on       ? 0x4 : 0));
}

/* ---- Modbus input registers (FC04, read-only) --------------------------- */
uint16_t fb_mb_input_read(const fb_point_t *p, uint16_t addr, bool *valid)
{
    if (valid) *valid = true;
    switch (addr) {
        case 0: return (uint16_t)fb_c100_to_d10(p->temp_c100);          /* 0.1 C */
        case 1: return p->humidity_valid
                       ? (uint16_t)(p->humidity_pct100 / 10) : 0;       /* 0.1 %RH */
        case 2: return running_state_bits(p);
        case 3: return p->occupied ? 1 : 0;
        case 4: return (uint16_t)(p->fault ? 0x1 : 0);
        case 5: return (uint16_t)clampi(p->fan_level, 0, 3);
        case 6: return p->fw_version;
        default: if (valid) *valid = false; return 0;
    }
}

/* ---- Modbus holding registers (FC03 read / FC06,16 write) --------------- */
uint16_t fb_mb_holding_read(const fb_point_t *p, uint16_t addr, bool *valid)
{
    if (valid) *valid = true;
    switch (addr) {
        case 0: return (uint16_t)clampi(p->mode, 0, 4);
        case 1: return (uint16_t)fb_c100_to_d10(p->heat_set_c100);
        case 2: return (uint16_t)fb_c100_to_d10(p->cool_set_c100);
        case 3: return (uint16_t)fb_c100_to_d10(p->unocc_heat_c100);
        case 4: return (uint16_t)fb_c100_to_d10(p->unocc_cool_c100);
        case 5: return (uint16_t)clampi(p->fan_speed, 0, 3);
        case 6: return (uint16_t)p->deadband_c10;
        case 7: return p->fahrenheit ? 1 : 0;
        case 8: return p->occ_manual_home ? 1 : 0;
        case 9: return (uint16_t)(p->occ_source ? 1 : 0);
        default: if (valid) *valid = false; return 0;
    }
}

fb_write_result_t fb_mb_holding_write(fb_point_t *p, uint16_t addr, uint16_t val)
{
    int16_t sv = (int16_t)val;   /* setpoints are signed 0.1 C on the wire */
    switch (addr) {
        case 0:
            if (val > 4) return FB_W_RANGE;
            p->mode = (int)val; return FB_W_OK;
        case 1:
            p->heat_set_c100 = clampi(fb_d10_to_c100(sv), FB_HEAT_MIN_C100, FB_HEAT_MAX_C100);
            return FB_W_OK;
        case 2:
            p->cool_set_c100 = clampi(fb_d10_to_c100(sv), FB_COOL_MIN_C100, FB_COOL_MAX_C100);
            return FB_W_OK;
        case 3:
            p->unocc_heat_c100 = clampi(fb_d10_to_c100(sv), FB_HEAT_MIN_C100, FB_HEAT_MAX_C100);
            return FB_W_OK;
        case 4:
            p->unocc_cool_c100 = clampi(fb_d10_to_c100(sv), FB_COOL_MIN_C100, FB_COOL_MAX_C100);
            return FB_W_OK;
        case 5:
            if (val > 3) return FB_W_RANGE;
            p->fan_speed = (int)val; return FB_W_OK;
        case 6:
            if (val > 100) return FB_W_RANGE;     /* 0..10.0 C deadband */
            p->deadband_c10 = (int)val; return FB_W_OK;
        case 7:
            p->fahrenheit = (val != 0); return FB_W_OK;
        case 8:
            p->occ_manual_home = (val != 0); return FB_W_OK;
        case 9:
            p->occ_source = (val != 0) ? 1 : 0; return FB_W_OK;
        default:
            return FB_W_BADADDR;
    }
}

/* ---- Modbus discrete inputs (FC02) -------------------------------------- */
bool fb_mb_discrete_read(const fb_point_t *p, uint16_t addr, bool *valid)
{
    if (valid) *valid = true;
    switch (addr) {
        case 0: return p->calling_heat;
        case 1: return p->calling_cool;
        case 2: return p->fan_on;
        case 3: return p->occupied;
        default: if (valid) *valid = false; return false;
    }
}

/* ---- BACnet present-values ---------------------------------------------- */
float fb_get_pv(const fb_point_t *p, fb_point_id_t id, bool *valid)
{
    if (valid) *valid = true;
    switch (id) {
        case FB_PT_ROOM_TEMP:     return p->temp_c100 / 100.0f;
        case FB_PT_HUMIDITY:
            if (valid) *valid = p->humidity_valid;
            return p->humidity_pct100 / 100.0f;
        case FB_PT_OCC_HEAT_SP:   return p->heat_set_c100 / 100.0f;
        case FB_PT_OCC_COOL_SP:   return p->cool_set_c100 / 100.0f;
        case FB_PT_UNOCC_HEAT_SP: return p->unocc_heat_c100 / 100.0f;
        case FB_PT_UNOCC_COOL_SP: return p->unocc_cool_c100 / 100.0f;
        case FB_PT_DEADBAND:      return p->deadband_c10 / 10.0f;
        case FB_PT_SYSTEM_MODE:   return (float)(clampi(p->mode, 0, 4) + 1);   /* 1-based MSV */
        case FB_PT_FAN_SPEED:     return (float)(clampi(p->fan_speed, 0, 3) + 1);
        case FB_PT_OCCUPANCY:     return p->occupied ? 1.0f : 0.0f;
        case FB_PT_HEAT_CALL:     return p->calling_heat ? 1.0f : 0.0f;
        case FB_PT_COOL_CALL:     return p->calling_cool ? 1.0f : 0.0f;
        case FB_PT_FAN_STATUS:    return p->fan_on ? 1.0f : 0.0f;
        default: if (valid) *valid = false; return 0.0f;
    }
}

static int c100_from_c(float c) { return (int)(c * 100.0f + (c >= 0 ? 0.5f : -0.5f)); }

fb_write_result_t fb_set_pv(fb_point_t *p, fb_point_id_t id, float value)
{
    switch (id) {
        case FB_PT_OCC_HEAT_SP:
            p->heat_set_c100 = clampi(c100_from_c(value), FB_HEAT_MIN_C100, FB_HEAT_MAX_C100);
            return FB_W_OK;
        case FB_PT_OCC_COOL_SP:
            p->cool_set_c100 = clampi(c100_from_c(value), FB_COOL_MIN_C100, FB_COOL_MAX_C100);
            return FB_W_OK;
        case FB_PT_UNOCC_HEAT_SP:
            p->unocc_heat_c100 = clampi(c100_from_c(value), FB_HEAT_MIN_C100, FB_HEAT_MAX_C100);
            return FB_W_OK;
        case FB_PT_UNOCC_COOL_SP:
            p->unocc_cool_c100 = clampi(c100_from_c(value), FB_COOL_MIN_C100, FB_COOL_MAX_C100);
            return FB_W_OK;
        case FB_PT_DEADBAND: {
            int d = (int)(value * 10.0f + 0.5f);
            if (d < 0 || d > 100) return FB_W_RANGE;
            p->deadband_c10 = d; return FB_W_OK;
        }
        case FB_PT_SYSTEM_MODE: {
            int m = (int)(value + 0.5f) - 1;     /* MSV is 1-based */
            if (m < 0 || m > 4) return FB_W_RANGE;
            p->mode = m; return FB_W_OK;
        }
        case FB_PT_FAN_SPEED: {
            int f = (int)(value + 0.5f) - 1;
            if (f < 0 || f > 3) return FB_W_RANGE;
            p->fan_speed = f; return FB_W_OK;
        }
        case FB_PT_OCCUPANCY:
            p->occ_manual_home = (value >= 0.5f); return FB_W_OK;
        /* read-only points */
        case FB_PT_ROOM_TEMP:
        case FB_PT_HUMIDITY:
        case FB_PT_HEAT_CALL:
        case FB_PT_COOL_CALL:
        case FB_PT_FAN_STATUS:
            return FB_W_READONLY;
        default:
            return FB_W_BADADDR;
    }
}
