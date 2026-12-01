#include "copro.h"

/* LC29H: NMEA every second, so 3 s of silence is a stuck receiver (its cold boot prints within 1 s, unverified).
 * Sensor hub: quiet with no sensor connected, so it is pinged with GetInfo (docs/SENSOR-HUB.md §3.4). */
const copro_cfg_t copro_gnss_cfg = { 3000, 20, 500, false };
const copro_cfg_t copro_hub_cfg = { 4000, 20, 500, true };

void copro_init(copro_t *c, const copro_cfg_t *cfg) { *c = (copro_t){ .cfg = *cfg, .state = CP_OFF }; }

static void up(copro_t *c, uint32_t now)
{
    c->state = CP_UP;
    c->since_ms = c->probed_ms = now;
}

void copro_want(copro_t *c, bool on, uint32_t now)
{
    if (!on) { c->state = CP_OFF; c->tries = 0; return; }
    if (c->state == CP_OFF) { c->tries = 0; up(c, now); }
}

void copro_alive(copro_t *c, uint32_t now)
{
    if (c->state != CP_UP) return;            /* bytes during reset or with the supply off are line noise */
    c->tries = 0;
    c->since_ms = c->probed_ms = now;
}

void copro_tick(copro_t *c, uint32_t now)
{
    uint32_t t = now - c->since_ms;
    switch (c->state) {
    case CP_UP:
        if (t < c->cfg.silent_ms) return;
        if (c->tries == 0) { c->state = CP_RESET; c->tries = 1; c->since_ms = now; }
        else if (c->tries == 1) { c->state = CP_CYCLE; c->tries = 2; c->since_ms = now; }
        else { c->state = CP_FAILED; c->failed++; }
        return;
    case CP_RESET:
        if (t >= c->cfg.reset_ms) up(c, now);
        return;
    case CP_CYCLE:
        if (t >= c->cfg.cycle_ms) up(c, now);
        return;
    default:
        return;
    }
}

bool copro_probe_due(copro_t *c, uint32_t now)
{
    if (c->state != CP_UP || !c->cfg.probe || now - c->probed_ms < c->cfg.silent_ms / 2) return false;
    c->probed_ms = now;
    return true;
}
