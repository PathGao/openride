#include "sensor.h"
#include <string.h>

static uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t u32(const uint8_t *p) { return u16(p) | (uint32_t)u16(p + 2) << 16; }

int sensor_parse_hr(const uint8_t *d, size_t n, uint16_t *bpm)
{
    if (n < 2) return -1;
    if (d[0] & 1) {
        if (n < 3) return -1;
        *bpm = u16(d + 1);
    } else {
        *bpm = d[1];
    }
    return 0;
}

int sensor_parse_csc(const uint8_t *d, size_t n, sensor_meas_t *out)
{
    memset(out, 0, sizeof *out);
    if (n < 1) return -1;
    size_t need = 1 + (d[0] & 1 ? 6 : 0) + (d[0] & 2 ? 4 : 0);
    if (n < need) return -1;
    const uint8_t *p = d + 1;
    if (d[0] & 1) {
        out->has_wheel = true;
        out->wheel_revs = u32(p);
        out->wheel_evt = u16(p + 4);
        p += 6;
    }
    if (d[0] & 2) {
        out->has_crank = true;
        out->crank_revs = u16(p);
        out->crank_evt = u16(p + 2);
    }
    return 0;
}

int sensor_parse_power(const uint8_t *d, size_t n, sensor_meas_t *out)
{
    memset(out, 0, sizeof *out);
    if (n < 4) return -1;
    uint16_t fl = u16(d);
    const uint8_t *p = d + 4, *end = d + n;
    out->has_power = true;
    out->power_w = (int16_t)u16(d + 2);
    if (fl & 0x01) p += 1;                  /* pedal power balance */
    if (fl & 0x04) p += 2;                  /* accumulated torque */
    if (fl & 0x10) {                        /* wheel revolutions, event time in 1/2048 s */
        if (end - p < 6) return -1;
        out->has_wheel = true;
        out->wheel_revs = u32(p);
        out->wheel_evt = u16(p + 4);
        out->wheel_evt_2048 = true;
        p += 6;
    }
    if (fl & 0x20) {
        if (end - p < 4) return -1;
        out->has_crank = true;
        out->crank_revs = u16(p);
        out->crank_evt = u16(p + 2);
    }
    return 0;
}

float sensor_rate_feed(sensor_rate_t *r, uint32_t revs, uint16_t evt)
{
    if (r->have && evt == r->evt) {
        if (++r->repeats >= SENSOR_STALE_REPEATS) r->rpm = 0;
    } else {
        if (r->have) {
            uint16_t dt = (uint16_t)(evt - r->evt);          /* both counters wrap */
            uint32_t dr = r->rev16 ? (uint16_t)(revs - r->revs) : revs - r->revs;
            r->rpm = dt ? dr * 60.0f * 1024.0f / dt : r->rpm;
        }
        r->have = true;
        r->revs = revs;
        r->evt = evt;
        r->repeats = 0;
    }
    return r->rpm;
}
