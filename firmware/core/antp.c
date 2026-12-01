#include "antp.h"
#include <string.h>

static uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

uint16_t antp_period(uint8_t t)
{
    switch (t) {
    case ANTP_POWER: return 8182;
    case ANTP_RADAR: return 4084;
    case ANTP_HR: return 8070;
    case ANTP_SPEED_CADENCE: return 8086;
    case ANTP_CADENCE: return 8102;
    case ANTP_SPEED: return 8118;
    default: return 0;
    }
}

bool antp_decode(uint8_t t, const uint8_t p[8], antp_reading_t *o)
{
    memset(o, 0, sizeof *o);
    switch (t) {
    case ANTP_HR:                          /* every page ends with beat time, beat count, computed heart rate */
        o->has_hr = true;
        o->hr_bpm = p[7];
        return true;
    case ANTP_POWER:
        if (p[0] != 0x10) return false;    /* standard power-only page; torque pages are not used yet */
        o->has_power = true;
        o->power_w = u16(p + 6);
        if (p[3] != 0xFF) { o->has_cadence_rpm = true; o->cadence_rpm = p[3]; }
        return true;
    case ANTP_SPEED_CADENCE:               /* one page, no page number */
        o->m.has_crank = true; o->m.crank_evt = u16(p); o->m.crank_revs = u16(p + 2);
        o->m.has_wheel = true; o->m.wheel_evt = u16(p + 4); o->m.wheel_revs = u16(p + 6);
        return true;
    case ANTP_SPEED:                       /* every page carries the counters in bytes 4-7 */
        o->m.has_wheel = true; o->m.wheel_evt = u16(p + 4); o->m.wheel_revs = u16(p + 6);
        return true;
    case ANTP_CADENCE:
        o->m.has_crank = true; o->m.crank_evt = u16(p + 4); o->m.crank_revs = u16(p + 6);
        return true;
    default:
        return false;
    }
}

bool antp_decode_radar(const uint8_t p[8], antp_radar_page_t *o)
{
    memset(o, 0, sizeof *o);
    if (p[0] != 48 && p[0] != 49) return false;
    o->has = true;
    o->first = p[0] == 48 ? 0 : 4;
    uint32_t ranges = p[3] | p[4] << 8 | (uint32_t)p[5] << 16;
    uint16_t speeds = u16(p + 6);
    for (int i = 0; i < 4; i++) {
        antp_target_t *t = &o->t[i];
        t->threat = p[1] >> (i * 2) & 3;
        if (!t->threat) continue;
        t->side = p[2] >> (i * 2) & 3;
        t->range_m = 3.125f * (ranges >> (i * 6) & 0x3F);
        t->closing_mps = 3.04f * (speeds >> (i * 4) & 0x0F);
    }
    return true;
}
