#include "wifi.h"

void wifi_init(wifi_t *w) { *w = (wifi_t){ .state = WIFI_OFF }; }

static uint8_t lowest(uint8_t jobs) { return jobs & (uint8_t)-jobs; }

static void start(wifi_t *w)
{
    w->state = WIFI_STARTING;
    w->running = 0;
    w->gen++;
}

/* Wi-Fi goes off; the jobs are kept for after the ride. */
static void park(wifi_t *w)
{
    w->state = WIFI_QUEUED;
    w->running = 0;
}

static void next(wifi_t *w)
{
    w->running = lowest(w->jobs);
    if (!w->running) w->state = WIFI_OFF;
}

bool wifi_step(wifi_t *w, const wifi_ev_t *e)
{
    bool now = e->type == WIFI_EV_READY || e->type == WIFI_EV_DONE || e->type == WIFI_EV_FAILED;
    if (now && e->gen != w->gen) return true;                     /* reply of an earlier power-on */
    switch (w->state) {
    case WIFI_OFF:
        switch (e->type) {
        case WIFI_EV_REQUEST:
            if (!(e->jobs & WIFI_JOB_ALL)) return true;
            w->jobs |= e->jobs & WIFI_JOB_ALL;
            if (e->riding) w->state = WIFI_QUEUED; else start(w);
            return true;
        default: return true;                                     /* ride edges; a late reply after FAILED (same gen) */
        }
    case WIFI_QUEUED:
        switch (e->type) {
        case WIFI_EV_REQUEST:
            w->jobs |= e->jobs & WIFI_JOB_ALL;
            if (!e->riding) start(w);                             /* the ride ended without telling us */
            return true;
        case WIFI_EV_RIDE_END: start(w); return true;
        default: return true;                                     /* RIDE_START again; no replies while off */
        }
    case WIFI_STARTING: case WIFI_ACTIVE:
        switch (e->type) {
        case WIFI_EV_REQUEST:
            w->jobs |= e->jobs & WIFI_JOB_ALL;
            if (e->riding) park(w);                               /* the ride began before its RIDE_START got here */
            return true;
        case WIFI_EV_RIDE_START: park(w); return true;           /* Wi-Fi off first, then GNSS may come on */
        case WIFI_EV_RIDE_END: return true;
        case WIFI_EV_READY:
            if (w->state == WIFI_ACTIVE) return true;             /* a second READY of the same power-on */
            w->state = WIFI_ACTIVE;
            next(w);
            return true;
        case WIFI_EV_DONE:
            if (w->state != WIFI_ACTIVE || e->jobs != w->running) return true;
            if (!e->ok) w->failed |= w->running;
            w->jobs &= (uint8_t)~w->running;
            next(w);
            return true;
        case WIFI_EV_FAILED:
            w->failed |= w->jobs;
            w->jobs = 0;
            w->running = 0;
            w->state = WIFI_OFF;
            return true;
        }
    }
    return false;
}

uint8_t wifi_take_failed(wifi_t *w)
{
    uint8_t f = w->failed;
    w->failed = 0;
    return f;
}
