/* Ambient light (design/light.md §1 and §6, ui.md Q3): one reading every 2 s with the light edge blanked, smoothed;
 * from it the light edge's ambient factor, the backlight level, and dark/bright edges that switch the backlight on
 * in a tunnel and off again outside. The curve numbers are proposals until measured on a prototype (light.md Q4). */
#ifndef OPENRIDE_ALS_H
#define OPENRIDE_ALS_H
#include <stdbool.h>
#include <stdint.h>

#define ALS_PERIOD_MS 2000
#define ALS_DARK_LUX 300.0f      /* below: dark (tunnel, dusk) */
#define ALS_BRIGHT_LUX 1000.0f   /* above: bright again; the gap keeps it from flapping at the threshold */

typedef enum { ALS_EV_NONE, ALS_EV_DARK, ALS_EV_BRIGHT } als_event_t;

typedef struct {
    bool valid, dark, tried;
    float log_lux;               /* smoothed log10(lux) */
    uint32_t last_ms;
} als_t;

void als_init(als_t *a);
/* true when a reading is due now; it counts as taken, so a sensor that fails to answer is asked once a period, not
 * every frame (each attempt blanks the light edge). */
bool als_due(als_t *a, uint32_t now_ms);
/* A reading taken now. Returns an edge when the smoothed light crosses into dark or back into bright. The first
 * reading only sets the state: switching the backlight at power-on is not the sensor's call. */
als_event_t als_feed(als_t *a, float lux, uint32_t now_ms);
float als_light_scale(const als_t *a);      /* light edge ambient factor, 0.08..1; 1 without a reading */
uint8_t als_backlight_pct(const als_t *a);  /* 20..100; 100 without a reading */

#endif
