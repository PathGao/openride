#include "cue.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

void cue_init(cue_t *c) { memset(c, 0, sizeof *c); }

static const int ambs[5] = { LIGHT_GNSS_SEARCH, LIGHT_GNSS_DR, LIGHT_PAUSED, LIGHT_AUTO_PAUSED, LIGHT_RECORDING };
/* The ambient layer for a state, -1 = none (a data colour covers the recording state). Dead reckoning goes over the
 * recording states as its rank says (gnss_dr 70 > paused 50 > recording 40), except a manual pause: ride_pause hands
 * the layer to `paused` (light.md 5.2), and resuming must find gnss_dr missing to bring it back. */
static int ambient(const cue_in_t *s)
{
    if (!s->fix) return LIGHT_GNSS_SEARCH;
    if (s->rec == 2 && !s->saving) return LIGHT_PAUSED;
    if (s->dr) return LIGHT_GNSS_DR;
    if (s->rec == 0 || s->saving) return -1;
    return s->rec == 3 ? LIGHT_AUTO_PAUSED : s->rule == CUE_RULE_NONE ? LIGHT_RECORDING : -1;
}

int32_t cue_turn_period(float d)
{
    if (isnan(d) || d > 300) return 0;
    return d <= 20 ? 800 : d <= 50 ? 1000 : d <= 150 ? 1200 : 1600;
}

static void op(cue_out_t *o, int anim, bool stop, const light_params_t *p)
{
    if (o->n_light == CUE_MAX_LIGHT) return;
    cue_light_t *l = &o->light[o->n_light++];
    l->anim = (int16_t)anim;
    l->stop = stop;
    l->p = p ? *p : light_params(anim, NULL);
}
static void on(cue_out_t *o, int anim) { op(o, anim, false, NULL); }
static void off(cue_out_t *o, int anim) { op(o, anim, true, NULL); }
static void sound(cue_out_t *o, audio_prompt_t p, bool always)
{
    if (o->n_prompt == CUE_MAX_PROMPT) return;
    o->always[o->n_prompt] = always;
    o->prompt[o->n_prompt++] = (uint8_t)p;
}

void cue_step(cue_t *c, const cue_in_t *in, cue_out_t *o)
{
    memset(o, 0, sizeof *o);
    cue_in_t l = c->init ? c->last : (cue_in_t){ .turn_dist_m = NAN, .fix = true, .battery_pct = 100 };
    bool first = !c->init;
    c->init = true;
    o->night_changed = first || in->night != l.night;

    /* recording (§5.2): start / pause edges, then the ambient layer follows the state */
    bool was = l.rec != 0 && !l.saving;
    if (in->rec == 1 && l.rec != 1) on(o, LIGHT_RIDE_START);                   /* start, resume, end of auto pause */
    if (in->rec == 2 && l.rec == 1) on(o, LIGHT_RIDE_PAUSE);                   /* its next_ambient is `paused` */
    if (l.saving && !in->saving && in->rec == 0) { on(o, LIGHT_RIDE_SAVE); sound(o, AUDIO_LONG, false); }
    if (in->laps > l.laps && was) { on(o, LIGHT_LAP); sound(o, AUDIO_SHORT, false); }
    int amb = ambient(in), lamb = first ? -1 : ambient(&l);
    if (first) for (int i = 0; i < 5; i++) if (ambs[i] != amb) off(o, ambs[i]);
    if (amb != lamb) {
        if (lamb >= 0) off(o, lamb);
        if (amb >= 0 && !(amb == LIGHT_PAUSED && l.rec == 1)) on(o, amb);
    }
    if (in->fix && !l.fix) on(o, LIGHT_GNSS_FIX);

    /* data colour (§5.5), while riding only (a pause shows its breathing instead): the zone preset while there is a
     * value, data_invalid when the sensor is gone */
    bool riding = in->rec == 1 && !in->saving, rode = l.rec == 1 && !l.saving;
    if (riding && in->rule != CUE_RULE_NONE && (in->rule != l.rule || in->zone != l.zone || !rode)) {
        int a = in->rule == CUE_RULE_HR ? LIGHT_HR_ZONE : LIGHT_POWER_ZONE;
        if (in->zone) {
            char z[4];
            snprintf(z, sizeof z, "Z%u", (unsigned)(in->zone > 7 ? 7 : in->zone));
            light_params_t p = light_params(a, z);
            op(o, a, false, &p);
        } else on(o, LIGHT_DATA_INVALID);
    }
    if ((!riding || in->rule == CUE_RULE_NONE) && rode && l.rule != CUE_RULE_NONE) {
        off(o, LIGHT_HR_ZONE); off(o, LIGHT_POWER_ZONE); off(o, LIGHT_DATA_INVALID);
    }

    /* navigation (§5.6) */
    int32_t per = cue_turn_period(in->turn_dist_m), lper = cue_turn_period(l.turn_dist_m);
    int side = per ? (in->turn_side == 1 ? LIGHT_TURN_LEFT : in->turn_side == 2 ? LIGHT_TURN_RIGHT : -1) : -1;
    int lside = lper ? (l.turn_side == 1 ? LIGHT_TURN_LEFT : l.turn_side == 2 ? LIGHT_TURN_RIGHT : -1) : -1;
    if (lside >= 0 && lside != side) off(o, lside);
    if (side >= 0 && (side != lside || per != lper)) {
        light_params_t p = light_params(side, NULL);
        p.v[LIGHT_P_PERIOD] = per;
        op(o, side, false, &p);
    }
    if (side < 0 || (in->turn_dist_m > 100 && !isnan(in->turn_dist_m))) c->near_warned = false;
    else if (!c->near_warned && in->turn_dist_m <= 100) { c->near_warned = true; sound(o, AUDIO_DOUBLE, false); }
    bool off_route = in->nav == CUE_NAV_OFF_ROUTE || in->nav == CUE_NAV_SELF_OFF;
    bool was_off = l.nav == CUE_NAV_OFF_ROUTE || l.nav == CUE_NAV_SELF_OFF;
    if (off_route && !was_off && l.nav != CUE_NAV_REROUTING && l.nav != CUE_NAV_REROUTE_FAILED) {
        on(o, LIGHT_OFF_ROUTE);                               /* next: rerouting */
        sound(o, AUDIO_TRIPLE, true);
    }
    if (in->nav == CUE_NAV_REROUTING && l.nav != CUE_NAV_REROUTING && !was_off) on(o, LIGHT_REROUTING);   /* else off_route's next */
    if ((was_off || l.nav == CUE_NAV_REROUTING) && (in->nav == CUE_NAV_ACTIVE || in->nav == CUE_NAV_SELF)) {
        off(o, LIGHT_OFF_ROUTE); off(o, LIGHT_REROUTING); on(o, LIGHT_REROUTE_DONE);
    }
    if (in->nav == CUE_NAV_REROUTE_FAILED && l.nav != CUE_NAV_REROUTE_FAILED) { off(o, LIGHT_REROUTING); on(o, LIGHT_REROUTE_FAIL); }
    if (in->nav == CUE_NAV_NONE && l.nav != CUE_NAV_NONE) { off(o, LIGHT_OFF_ROUTE); off(o, LIGHT_REROUTING); }
    if (in->nav == CUE_NAV_ARRIVED && l.nav != CUE_NAV_ARRIVED) { on(o, LIGHT_ARRIVE); sound(o, AUDIO_LONG, false); }

    /* radar (§5.6): fast over turn, approaching under it */
    if (in->radar != l.radar) {
        if (in->radar != 2) off(o, LIGHT_RADAR_FAST);
        if (in->radar != 1) off(o, LIGHT_RADAR_NEAR);
        if (in->radar == 2) { on(o, LIGHT_RADAR_FAST); sound(o, AUDIO_TRIPLE, false); }
        if (in->radar == 1) { on(o, LIGHT_RADAR_NEAR); if (l.radar == 0) sound(o, AUDIO_SHORT, false); }
    }

    /* device (§5.7): crossing 20 % and 10 % while discharging; a paired sensor dropping out and coming back */
    if (in->discharging && in->battery_pct <= 20 && (l.battery_pct > 20 || (in->battery_pct <= 10 && l.battery_pct > 10))) {
        light_params_t p = light_params(LIGHT_BATTERY_LOW, in->battery_pct <= 10 ? "10%" : "20%");
        op(o, LIGHT_BATTERY_LOW, false, &p);
        sound(o, AUDIO_TRIPLE, true);
    }
    uint8_t lost = in->sens_paired & ~in->sens_on, was_lost = l.sens_paired & ~l.sens_on;
    if (lost & l.sens_on) on(o, LIGHT_SENSOR_LOST);
    if (in->sens_on & was_lost) on(o, LIGHT_SENSOR_BACK);

    /* shift advice (§5.4): the model debounces; each new advice plays once */
    if (in->shift && in->shift != l.shift && riding) on(o, in->shift == 1 ? LIGHT_SHIFT_UP : LIGHT_SHIFT_DOWN);

    c->last = *in;
}

void cue_apply_light(const cue_out_t *o, light_t *l)
{
    for (int i = 0; i < o->n_light; i++) {
        if (o->light[i].stop) light_stop(l, o->light[i].anim);
        else light_trigger(l, o->light[i].anim, &o->light[i].p);
    }
}
