#include "als.h"
#include <math.h>

void als_init(als_t *a) { *a = (als_t){ 0 }; }

bool als_due(als_t *a, uint32_t now)
{
    if (a->tried && now - a->last_ms < ALS_PERIOD_MS) return false;
    a->tried = true;
    a->last_ms = now;
    return true;
}

als_event_t als_feed(als_t *a, float lux, uint32_t now)
{
    float l = log10f(lux > 0.1f ? lux : 0.1f);
    a->last_ms = now;
    if (!a->valid) {
        a->valid = true;
        a->log_lux = l;
        a->dark = lux < ALS_DARK_LUX;
        return ALS_EV_NONE;
    }
    a->log_lux += (l - a->log_lux) * 0.5f;           /* two readings (4 s) to follow a step: a shadow does not count */
    if (!a->dark && a->log_lux < log10f(ALS_DARK_LUX)) { a->dark = true; return ALS_EV_DARK; }
    if (a->dark && a->log_lux > log10f(ALS_BRIGHT_LUX)) { a->dark = false; return ALS_EV_BRIGHT; }
    return ALS_EV_NONE;
}

/* log-linear between 1 lux (night) and 30 000 lux (direct sun) */
static float span(const als_t *a) { float t = a->log_lux / log10f(30000); return t < 0 ? 0 : t > 1 ? 1 : t; }

float als_light_scale(const als_t *a) { return a->valid ? 0.08f + 0.92f * span(a) : 1; }
uint8_t als_backlight_pct(const als_t *a) { return a->valid ? (uint8_t)(20 + 80 * span(a) + 0.5f) : 100; }
