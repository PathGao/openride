/* light thread (FIRMWARE §3.2): the only user of the LED driver and the ambient light sensor. Runs the engine at
 * 50 Hz while anything is lit or queued, otherwise sleeps on its queue; every 2 s blanks the edge for als_blank_ms
 * and reads the sensor (design/light.md §1). Cue operations come from the ui thread. */
#include <string.h>
#include "svc.h"
#include "als.h"
#include "light.h"
#include "hal_als.h"
#include "hal_leds.h"

void svc_light(void *arg)
{
    static light_t l;
    static als_t als;
    const int layout = light_def.default_layout;
    const light_layout_t *L = &light_def.layouts[layout];
    light_init(&l);
    als_init(&als);
    bool leds = hal_leds_init(L->channel_ma), sensor = hal_als_init();
    rt_kprintf("light: driver %d sensor %d\n", leds, sensor);
    bool active = false, asleep = true;
    uint32_t last = rt_tick_get_millisecond(), dark_since = last;
    static const uint8_t off[LIGHT_MAX_PHYS][3];
    svc_msg_t m;
    for (;;) {
        int32_t wait = active ? 20 : sensor ? ALS_PERIOD_MS : -1;
        while (svc_recv(SVC_LIGHT, &m, wait)) {
            if (m.type == MSG_LIGHT_OP) {
                cue_light_t op;
                memcpy(&op, m.data, sizeof op);
                if (op.stop) light_stop(&l, op.anim); else light_trigger(&l, op.anim, &op.p);
            } else if (m.type == MSG_LIGHT_NIGHT) light_set_night(&l, m.data[0]);
            wait = 0;
        }
        uint32_t now = rt_tick_get_millisecond();
        if (sensor && als_due(&als, now)) {
            float lux;
            if (leds) hal_leds_set(off, L->n);
            rt_thread_mdelay(light_def.als_blank_ms);
            if (hal_als_read_lux(&lux)) {
                uint8_t e[2] = { (uint8_t)als_feed(&als, lux, now), als_backlight_pct(&als) };
                svc_post(SVC_UI, MSG_ALS, e, 2);
            }
        }
        /* an idle engine has no clock: the first frame after a trigger starts at 0, not at the idle time */
        uint32_t dt = active ? now - last : 0;
        last = now;
        light_px_t f[LIGHT_NL];
        active = light_step(&l, dt, f);
        if (!leds) continue;
        uint8_t rgb[LIGHT_MAX_PHYS][3];
        light_output(f, layout, als_light_scale(&als), l.night, rgb);
        bool lit = false;
        for (int i = 0; i < L->n; i++) lit |= rgb[i][0] | rgb[i][1] | rgb[i][2];
        if (lit) { dark_since = now; if (asleep) { hal_leds_sleep(false); asleep = false; } }
        if (!asleep) hal_leds_set((const uint8_t (*)[3])rgb, L->n);
        if (!lit && !asleep && now - dark_since > 1000) { hal_leds_sleep(true); asleep = true; }   /* light.md §7 */
    }
}
