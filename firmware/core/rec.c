#include "rec.h"
#include <string.h>

void rec_init(rec_t *r) { r->state = REC_IDLE; r->then = REC_THEN_NONE; }

static bool recording(rec_state_t s) { return s == REC_ACTIVE || s == REC_AUTO_PAUSED || s == REC_PAUSED; }

/* Leaving the device (USB, power off) never loses a ride: anything open is saved first. */
static void leave(rec_t *r, rec_then_t then, rec_actions_t *a)
{
    if (r->state == REC_SAVING) { r->then = then; return; }
    if (recording(r->state)) { r->state = REC_SAVING; r->then = then; a->save = true; return; }
    if (then == REC_THEN_USB) a->usb = true; else a->power_off = true;
}

bool rec_step(rec_t *r, rec_event_t ev, rec_actions_t *a)
{
    memset(a, 0, sizeof *a);
    rec_state_t s = r->state;
    switch (ev) {
    case REC_EV_K4_SHORT:
        if (s == REC_IDLE) { r->state = REC_ACTIVE; a->start = true; }
        else if (s == REC_ACTIVE || s == REC_AUTO_PAUSED) r->state = REC_PAUSED;
        else if (s == REC_PAUSED) r->state = REC_ACTIVE;
        return true;                       /* SAVING: ignored */
    case REC_EV_K4_LONG:
        if (s == REC_ACTIVE) a->lap = true;
        return true;
    case REC_EV_SLOW:
        if (s == REC_ACTIVE) r->state = REC_AUTO_PAUSED;
        return true;
    case REC_EV_MOVING:
        if (s == REC_AUTO_PAUSED) r->state = REC_ACTIVE;   /* a manual pause never resumes by itself */
        return true;
    case REC_EV_END:
        if (s == REC_PAUSED) { r->state = REC_SAVING; r->then = REC_THEN_NONE; a->save = true; return true; }
        return s == REC_SAVING;
    case REC_EV_USB:       leave(r, REC_THEN_USB, a); return true;
    case REC_EV_POWER_OFF: leave(r, REC_THEN_OFF, a); return true;
    case REC_EV_SAVED:
        if (s != REC_SAVING) return false;
        r->state = REC_IDLE;
        a->usb = r->then == REC_THEN_USB; a->power_off = r->then == REC_THEN_OFF;
        r->then = REC_THEN_NONE;
        return true;
    case REC_EV_STORAGE_FAIL:
        if (s == REC_IDLE) return true;
        a->stopped = true;
        a->usb = r->then == REC_THEN_USB; a->power_off = r->then == REC_THEN_OFF;
        r->state = REC_IDLE; r->then = REC_THEN_NONE;
        return true;
    }
    return false;
}

int rec_link_state(rec_state_t s)
{
    switch (s) {   /* openride_link_RecordingState values */
    case REC_ACTIVE: return 1;
    case REC_AUTO_PAUSED: return 3;
    case REC_PAUSED: case REC_SAVING: return 2;
    default: return 0;
    }
}
