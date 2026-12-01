#include "power.h"

bool power_reading(power_t *p, uint16_t mv, bool discharging)
{
    if (!discharging) { p->low = 0; p->fired = false; return false; }
    p->low = mv && mv < POWER_CRITICAL_MV ? (uint8_t)(p->low < 255 ? p->low + 1 : 255) : 0;   /* 0 mV: no reading */
    if (p->low < POWER_CRITICAL_N || p->fired) return false;
    p->fired = true;
    return true;
}
