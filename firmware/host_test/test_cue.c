/* Cues from the ride state: light operations and prompt sounds, each on an edge only; run through the engine for
 * what ends up on the edge. */
#include <math.h>
#include <string.h>
#include "check.h"
#include "cue.h"

static cue_t c;
static cue_out_t o;
static cue_in_t in;
static light_t L;

static void step(void) { cue_step(&c, &in, &o); cue_apply_light(&o, &L); }
static void run(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 20) light_step(&L, 20, NULL); }
static bool has_on(int anim) { for (int i = 0; i < o.n_light; i++) if (o.light[i].anim == anim && !o.light[i].stop) return true; return false; }
static bool has_prompt(int p) { for (int i = 0; i < o.n_prompt; i++) if (o.prompt[i] == p) return true; return false; }
static void reset(void)
{
    cue_init(&c); light_init(&L);
    in = (cue_in_t){ .turn_dist_m = NAN, .fix = true };
    step();
}

static void turn_by_distance(void)
{
    CHECK_EQ(cue_turn_period(NAN), 0);
    CHECK_EQ(cue_turn_period(301), 0);
    CHECK_EQ(cue_turn_period(300), 1600);
    CHECK_EQ(cue_turn_period(150), 1200);
    CHECK_EQ(cue_turn_period(50), 1000);
    CHECK_EQ(cue_turn_period(20), 800);
    reset();
    in.rec = 1; in.nav = CUE_NAV_ACTIVE; in.turn_side = 1; in.turn_dist_m = 400;
    step();
    CHECK(!light_active(&L, LIGHT_TURN_LEFT));
    in.turn_dist_m = 280;
    step();
    CHECK(light_active(&L, LIGHT_TURN_LEFT));
    in.turn_dist_m = 260;
    step();
    CHECK_EQ(o.n_light, 0);                                   /* same band: nothing */
    in.turn_dist_m = 90;
    step();
    CHECK(has_on(LIGHT_TURN_LEFT) && o.light[0].p.v[LIGHT_P_PERIOD] == 1200);
    CHECK(has_prompt(AUDIO_DOUBLE));                          /* near turn, once */
    in.turn_dist_m = 60;
    step();
    CHECK(!has_prompt(AUDIO_DOUBLE));
    in.turn_side = 2; in.turn_dist_m = 250;                   /* past it: next maneuver is a right turn */
    step();
    CHECK(!light_active(&L, LIGHT_TURN_LEFT) && light_active(&L, LIGHT_TURN_RIGHT));
    in.turn_dist_m = NAN;
    step();
    CHECK(!light_active(&L, LIGHT_TURN_RIGHT));
}

static void recording_edges(void)
{
    reset();
    in.rec = 1;
    step();
    CHECK(has_on(LIGHT_RIDE_START) && has_on(LIGHT_RECORDING));
    in.rule = CUE_RULE_POWER; in.zone = 4;
    step();
    CHECK(!light_active(&L, LIGHT_RECORDING) && light_active(&L, LIGHT_POWER_ZONE));
    for (int i = 0; i < LIGHT_MAX_ITEMS; i++)
        if (L.it[i].anim == LIGHT_POWER_ZONE) CHECK_EQ(L.it[i].p.v[LIGHT_P_COLOR], LIGHT_COL_PAL(LIGHT_C_YELLOW));
    in.zone = 0;                                              /* power meter gone */
    step();
    CHECK(light_active(&L, LIGHT_DATA_INVALID));
    in.laps = 1;
    step();
    CHECK(has_on(LIGHT_LAP) && has_prompt(AUDIO_SHORT));
    in.rec = 2;                                               /* manual pause: collapse, then breathing */
    step();
    CHECK(has_on(LIGHT_RIDE_PAUSE) && !has_on(LIGHT_PAUSED) && !light_active(&L, LIGHT_DATA_INVALID));
    run(1900);                                                /* ride_start (queued first) then ride_pause */
    CHECK(light_active(&L, LIGHT_PAUSED));
    in.saving = true;
    step();
    CHECK(!light_active(&L, LIGHT_PAUSED));
    in.saving = false; in.rec = 0;
    step();
    CHECK(has_on(LIGHT_RIDE_SAVE) && has_prompt(AUDIO_LONG));
    step();
    CHECK_EQ(o.n_light, 0);
    CHECK_EQ(o.n_prompt, 0);
}

static void nav_and_radar(void)
{
    reset();
    in.rec = 1; in.nav = CUE_NAV_ACTIVE;
    step();
    in.nav = CUE_NAV_OFF_ROUTE;
    step();
    CHECK(has_on(LIGHT_OFF_ROUTE) && has_prompt(AUDIO_TRIPLE) && o.always[0]);
    in.nav = CUE_NAV_REROUTING;
    step();
    CHECK(!has_on(LIGHT_REROUTING));                          /* off_route's own next starts it */
    run(1300);
    CHECK(light_active(&L, LIGHT_REROUTING));
    in.nav = CUE_NAV_ACTIVE;
    step();
    CHECK(has_on(LIGHT_REROUTE_DONE) && !light_active(&L, LIGHT_REROUTING));
    /* off route and back before the pulse finished: no rerouting left behind */
    in.nav = CUE_NAV_OFF_ROUTE; step();
    in.nav = CUE_NAV_ACTIVE; step();
    run(1500);
    CHECK(!light_active(&L, LIGHT_REROUTING));
    in.radar = 1;
    step();
    CHECK(light_active(&L, LIGHT_RADAR_NEAR) && has_prompt(AUDIO_SHORT));
    in.radar = 2;
    step();
    CHECK(light_active(&L, LIGHT_RADAR_FAST) && !light_active(&L, LIGHT_RADAR_NEAR) && has_prompt(AUDIO_TRIPLE));
    in.radar = 0;
    step();
    CHECK(!light_active(&L, LIGHT_RADAR_FAST));
    in.shift = 1;
    step();
    CHECK(has_on(LIGHT_SHIFT_UP));
    step();
    CHECK(!has_on(LIGHT_SHIFT_UP));
    in.nav = CUE_NAV_ARRIVED;
    step();
    CHECK(has_on(LIGHT_ARRIVE) && has_prompt(AUDIO_LONG));
}

/* A turn that keeps the left shoulder for longer than the 3 s one-shot queue: approaching traffic is a loop and
 * waits, so it shows as soon as the turn is done, with no further step re-triggering it. */
static void radar_near_after_long_turn(void)
{
    reset();
    in.rec = 1; in.nav = CUE_NAV_ACTIVE; in.turn_side = 1; in.turn_dist_m = 200;
    step();
    in.radar = 1;
    step();
    run(6000);
    step();
    CHECK_EQ(light_top(&L), LIGHT_TURN_LEFT);
    in.turn_dist_m = NAN;
    step();
    run(40);
    CHECK_EQ(light_top(&L), LIGHT_RADAR_NEAR);
}

/* Low battery on crossing 20 % and 10 % while discharging, never on charge; a paired sensor's drop and return. */
static void device_alerts(void)
{
    reset();
    in.battery_pct = 25; in.discharging = true;
    step();
    CHECK(!has_on(LIGHT_BATTERY_LOW));
    in.battery_pct = 20;
    step();
    CHECK(has_on(LIGHT_BATTERY_LOW) && has_prompt(AUDIO_TRIPLE) && o.always[0]);
    CHECK_EQ(o.light[0].p.v[LIGHT_P_REPEAT], 2);
    in.battery_pct = 15;
    step();
    CHECK(!has_on(LIGHT_BATTERY_LOW) && o.n_prompt == 0);
    in.battery_pct = 10;
    step();
    CHECK(has_on(LIGHT_BATTERY_LOW));
    CHECK_EQ(o.light[0].p.v[LIGHT_P_REPEAT], 3);
    in.battery_pct = 25; step();
    in.discharging = false; in.battery_pct = 5;           /* charging: no alert */
    step();
    CHECK(!has_on(LIGHT_BATTERY_LOW));

    in.sens_paired = 3; in.sens_on = 3;
    step();
    CHECK(o.n_light == 0);
    in.sens_on = 1;
    step();
    CHECK(has_on(LIGHT_SENSOR_LOST));
    in.sens_paired = 1;                                   /* forgetting the lost sensor is not a return */
    step();
    CHECK(o.n_light == 0);
    in.sens_paired = 3;
    step();
    in.sens_on = 3;
    step();
    CHECK(has_on(LIGHT_SENSOR_BACK));
}

/* Position ambient (light.md 5.7): dead reckoning over the recording ambients but under a manual pause. */
static void position_ambient(void)
{
    reset();
    in.rec = 1;
    step();
    CHECK(light_active(&L, LIGHT_RECORDING));
    in.dr = true;                                             /* tunnel */
    step();
    CHECK(light_active(&L, LIGHT_GNSS_DR) && !light_active(&L, LIGHT_RECORDING) && !has_on(LIGHT_GNSS_FIX));
    in.rec = 2;                                               /* manual pause: ride_pause hands over to paused */
    step();
    run(1900);
    CHECK(light_active(&L, LIGHT_PAUSED) && !light_active(&L, LIGHT_GNSS_DR));
    in.rec = 1;                                               /* resume, still in the tunnel */
    step();
    CHECK(light_active(&L, LIGHT_GNSS_DR) && !light_active(&L, LIGHT_PAUSED));
    in.rec = 3;                                               /* auto pause has no entry animation: reckoning stays */
    step();
    CHECK(light_active(&L, LIGHT_GNSS_DR) && !light_active(&L, LIGHT_AUTO_PAUSED));
    in.rec = 1; in.dr = false;                                /* out of the tunnel */
    step();
    CHECK(!light_active(&L, LIGHT_GNSS_DR) && light_active(&L, LIGHT_RECORDING) && !has_on(LIGHT_GNSS_FIX));
    in.fix = false;
    step();
    CHECK(light_active(&L, LIGHT_GNSS_SEARCH) && !light_active(&L, LIGHT_RECORDING));
}

int main(void)
{
    RUN(turn_by_distance); RUN(recording_edges); RUN(nav_and_radar); RUN(radar_near_after_long_turn); RUN(device_alerts); RUN(position_ambient);
    return DONE();
}
