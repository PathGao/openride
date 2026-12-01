/* Light edge engine against design/light.md: safety checks (§9), arbitration and preempt rules (§4), output (§6). */
#include <string.h>
#include "check.h"
#include "light.h"

static light_px_t F[LIGHT_NL];
static void run(light_t *l, uint32_t ms) { for (uint32_t t = 0; t < ms; t += 20) light_step(l, 20, F); }
static light_item_state_t state(light_t *l, int anim)
{
    for (int i = 0; i < LIGHT_MAX_ITEMS; i++) if (l->it[i].anim == anim) return l->it[i].state;
    return (light_item_state_t)-1;
}
static uint32_t local(light_t *l, int anim)
{
    for (int i = 0; i < LIGHT_MAX_ITEMS; i++) if (l->it[i].anim == anim) return l->it[i].local_ms;
    return 0;
}
static void trig(light_t *l, int anim, const char *preset) { light_params_t p = light_params(anim, preset); light_trigger(l, anim, &p); }
static float zone_v(int z) { float m = 0; for (int i = 4 * z; i < 4 * z + 4; i++) if (F[i].v > m) m = F[i].v; return m; }

static void test_builtin_pass_safety(void)
{
    for (int a = 0; a < LIGHT_N_BUILTIN; a++) {
        unsigned bad = light_validate(&light_anims[a], false);
        if (bad) printf("  %s: %#x\n", light_anims[a].id, bad);
        CHECK_EQ(bad, 0);
    }
    CHECK_EQ(light_validate(&light_anims[LIGHT_PLUGIN_TIRE_LOW], true), 0);
    unsigned bad = light_validate(&light_anims[LIGHT_PLUGIN_POLICE], true);
    CHECK(bad & LIGHT_BAD_FLASH);
    CHECK(bad & LIGHT_BAD_RED_BLUE);
    CHECK(bad & LIGHT_BAD_ZONE);
    CHECK(bad & LIGHT_BAD_BRIGHT);
    /* a built-in shoulder animation submitted as a plugin is refused for the zone and the layer */
    CHECK(light_validate(&light_anims[LIGHT_TURN_LEFT], true) & LIGHT_BAD_ZONE);
    CHECK(light_validate(&light_anims[LIGHT_TURN_LEFT], true) & LIGHT_BAD_LAYER);
}

static void test_render_turn(void)
{
    light_params_t p = light_params(LIGHT_TURN_LEFT, "50 m");
    CHECK_EQ(p.v[LIGHT_P_PERIOD], 1000);
    light_px_t f[LIGHT_NL] = { 0 };
    light_render(&light_anims[LIGHT_TURN_LEFT], &p, false, 60, f, 0xFFF);
    for (int i = 0; i < 4; i++) { CHECK_NEAR(f[i].v, 1, 1e-3); CHECK_NEAR(f[i].r, 255, 0.5); CHECK_NEAR(f[i].g, 0x5A, 0.5); }
    for (int i = 4; i < 12; i++) CHECK_EQ(f[i].v, 0);
    memset(f, 0, sizeof f);
    light_render(&light_anims[LIGHT_TURN_LEFT], &p, false, 1060, f, 0xFFF);   /* loops */
    CHECK_NEAR(f[0].v, 1, 1e-3);
    memset(f, 0, sizeof f);
    light_render(&light_anims[LIGHT_TURN_LEFT], &p, false, 600, f, 0xFFF);    /* dark rest of the period */
    CHECK_EQ(f[0].v, 0);
    /* night swaps white for the warm white */
    light_params_t q = light_params(LIGHT_LAP, NULL);
    memset(f, 0, sizeof f);
    light_render(&light_anims[LIGHT_LAP], &q, true, 100, f, 0xFFF);
    CHECK_NEAR(f[5].b, 0xA8, 0.5);
}

/* light.md §4 example: power Z4, shift advice, 0.6 s later a left turn takes L; the shift gives way as a whole
 * and is dropped; the centre keeps the data colour at 30 %. */
static void test_turn_drops_shift(void)
{
    light_t l;
    light_init(&l);
    trig(&l, LIGHT_POWER_ZONE, "Z4");
    run(&l, 1000);
    CHECK_NEAR(zone_v(LIGHT_Z_C), 0.6, 0.01);
    trig(&l, LIGHT_SHIFT_UP, NULL);
    run(&l, 600);
    CHECK_EQ(light_top(&l), LIGHT_SHIFT_UP);
    trig(&l, LIGHT_TURN_LEFT, NULL);
    run(&l, 40);
    CHECK_EQ(light_top(&l), LIGHT_TURN_LEFT);
    CHECK(!light_active(&l, LIGHT_SHIFT_UP));
    CHECK_EQ(zone_v(LIGHT_Z_R), 0);                     /* R is free but the shift is gone */
    run(&l, 400);                                       /* after the 150 ms crossfade */
    CHECK_NEAR(zone_v(LIGHT_Z_C), 0.6 * 0.3, 0.01);     /* focus_dim */
}

/* 快速接近 95 > 转向 90 > 一般接近 85 > 换挡 (coach). */
static void test_alert_ranks(void)
{
    light_t l;
    light_init(&l);
    trig(&l, LIGHT_TURN_LEFT, NULL);
    run(&l, 200);
    trig(&l, LIGHT_RADAR_NEAR, NULL);
    run(&l, 200);
    CHECK_EQ(light_top(&l), LIGHT_TURN_LEFT);
    CHECK_EQ(state(&l, LIGHT_RADAR_NEAR), LIGHT_WAIT);   /* never started: queues, does not take R alone */
    CHECK_EQ(zone_v(LIGHT_Z_R), 0);
    trig(&l, LIGHT_RADAR_FAST, NULL);
    run(&l, 40);
    CHECK_EQ(light_top(&l), LIGHT_RADAR_FAST);
    CHECK_EQ(state(&l, LIGHT_TURN_LEFT), LIGHT_SUSP_FOLLOW);
    uint32_t t0 = local(&l, LIGHT_TURN_LEFT);
    run(&l, 1000);
    CHECK_EQ(local(&l, LIGHT_TURN_LEFT), t0 + 1000);     /* follow: the clock keeps running hidden */
    light_stop(&l, LIGHT_RADAR_FAST);
    run(&l, 40);
    CHECK_EQ(light_top(&l), LIGHT_TURN_LEFT);
    light_stop(&l, LIGHT_TURN_LEFT);
    run(&l, 40);
    CHECK_EQ(light_top(&l), LIGHT_RADAR_NEAR);
    /* a loop is a state: a turn that starts while fast traffic holds both shoulders for 5 s is not lost */
    light_init(&l);
    trig(&l, LIGHT_RADAR_FAST, NULL);
    run(&l, 100);
    trig(&l, LIGHT_TURN_LEFT, NULL);
    run(&l, 5000);
    CHECK_EQ(state(&l, LIGHT_TURN_LEFT), LIGHT_WAIT);
    light_stop(&l, LIGHT_RADAR_FAST);
    run(&l, 40);
    CHECK_EQ(light_top(&l), LIGHT_TURN_LEFT);
    /* a coach animation waits behind an alert and is dropped after its ttl */
    light_init(&l);
    trig(&l, LIGHT_TURN_RIGHT, NULL);
    run(&l, 100);
    trig(&l, LIGHT_SHIFT_DOWN, NULL);
    run(&l, 2900);
    CHECK_EQ(state(&l, LIGHT_SHIFT_DOWN), LIGHT_WAIT);
    run(&l, 200);
    CHECK(!light_active(&l, LIGHT_SHIFT_DOWN));
}

static void test_preempt_kinds(void)
{
    light_t l;
    /* resume: saved animation stops its clock while a centre alert plays, then goes on */
    light_init(&l);
    trig(&l, LIGHT_RIDE_SAVE, NULL);
    run(&l, 500);
    trig(&l, LIGHT_BATTERY_LOW, "20%");
    run(&l, 40);
    CHECK_EQ(light_top(&l), LIGHT_BATTERY_LOW);
    CHECK_EQ(state(&l, LIGHT_RIDE_SAVE), LIGHT_SUSP);
    uint32_t t0 = local(&l, LIGHT_RIDE_SAVE);
    run(&l, 2000);
    CHECK_EQ(local(&l, LIGHT_RIDE_SAVE), t0);
    run(&l, 1000);                                       /* battery_low: 2 x 1.4 s */
    CHECK(!light_active(&l, LIGHT_BATTERY_LOW));
    CHECK_EQ(light_top(&l), LIGHT_RIDE_SAVE);
    CHECK(local(&l, LIGHT_RIDE_SAVE) > t0);
    /* restart: off route starts over after a system animation in the centre */
    light_init(&l);
    trig(&l, LIGHT_OFF_ROUTE, NULL);
    run(&l, 600);
    trig(&l, LIGHT_PAIR_FAIL, NULL);
    run(&l, 40);
    CHECK_EQ(local(&l, LIGHT_OFF_ROUTE), 0);
    run(&l, 1000);
    CHECK_EQ(light_top(&l), LIGHT_OFF_ROUTE);
    run(&l, 1300);                                       /* then next: rerouting */
    CHECK(!light_active(&l, LIGHT_OFF_ROUTE));
    CHECK(light_active(&l, LIGHT_REROUTING));
    /* drop: lap interrupted is not replayed */
    light_init(&l);
    trig(&l, LIGHT_LAP, NULL);
    run(&l, 100);
    trig(&l, LIGHT_PAIR_FAIL, NULL);
    run(&l, 40);
    CHECK(!light_active(&l, LIGHT_LAP));
    /* defer: low battery queued behind a system loop expires after 3 s */
    light_init(&l);
    trig(&l, LIGHT_USB, NULL);
    run(&l, 100);
    trig(&l, LIGHT_BATTERY_LOW, "10%");
    run(&l, 3100);
    CHECK(!light_active(&l, LIGHT_BATTERY_LOW));
}

static void test_retrigger_and_layers(void)
{
    light_t l;
    light_init(&l);
    trig(&l, LIGHT_TURN_LEFT, "300 m");
    run(&l, 500);
    uint32_t t0 = local(&l, LIGHT_TURN_LEFT);
    trig(&l, LIGHT_TURN_LEFT, "路口");                    /* a loop keeps its clock and takes the new period */
    run(&l, 20);
    CHECK_EQ(local(&l, LIGHT_TURN_LEFT), t0 + 20);
    for (int i = 0; i < LIGHT_MAX_ITEMS; i++)
        if (l.it[i].anim == LIGHT_TURN_LEFT) CHECK_EQ(l.it[i].p.v[LIGHT_P_PERIOD], 800);
    trig(&l, LIGHT_LAP, NULL);                            /* L is taken: lap waits */
    run(&l, 100);
    trig(&l, LIGHT_LAP, NULL);                            /* a one-shot starts over */
    for (int i = 0; i < LIGHT_MAX_ITEMS; i++) if (l.it[i].anim == LIGHT_LAP) CHECK_EQ(l.it[i].wait_ms, 0);
    /* data is single-loop: heart rate replaces power */
    light_init(&l);
    trig(&l, LIGHT_POWER_ZONE, "Z2");
    trig(&l, LIGHT_HR_ZONE, "Z3");
    run(&l, 20);
    CHECK(!light_active(&l, LIGHT_POWER_ZONE));
    CHECK(light_active(&l, LIGHT_HR_ZONE));
    /* next_ambient: manual pause collapses, then the paused breathing stays */
    trig(&l, LIGHT_RIDE_PAUSE, NULL);
    run(&l, 900);
    CHECK(light_active(&l, LIGHT_PAUSED));
}

/* Data colour change crossfades over 800 ms instead of jumping (rule 7). */
static void test_data_crossfade(void)
{
    light_t l;
    light_init(&l);
    trig(&l, LIGHT_POWER_ZONE, "Z3");
    run(&l, 2000);
    float g3 = F[4].g;
    trig(&l, LIGHT_POWER_ZONE, "Z4");
    run(&l, 400);
    CHECK(F[4].r > 0 && F[4].r < 255);                   /* halfway between green and yellow */
    CHECK(F[4].g < g3 + 1);
    run(&l, 600);
    CHECK_NEAR(F[4].r, 255, 1);
    /* a main animation starting does not fade in: the first flash is full */
    trig(&l, LIGHT_TURN_RIGHT, "路口");
    run(&l, 60);
    CHECK_NEAR(zone_v(LIGHT_Z_R), 1, 0.05);
}

/* L4 interleavings: the same triggers in either order give the same frame; an animation that is cancelled while
 * another waits lets the waiting one start; a stop for something already dropped is harmless. */
static void test_interleave(void)
{
    light_t a, b;
    light_px_t fa[LIGHT_NL], fb[LIGHT_NL];
    light_init(&a); light_init(&b);
    trig(&a, LIGHT_SHIFT_UP, NULL); trig(&a, LIGHT_TURN_LEFT, NULL); trig(&a, LIGHT_RADAR_FAST, NULL);
    trig(&b, LIGHT_RADAR_FAST, NULL); trig(&b, LIGHT_TURN_LEFT, NULL); trig(&b, LIGHT_SHIFT_UP, NULL);
    for (int t = 0; t < 50; t++) { light_step(&a, 20, fa); light_step(&b, 20, fb); }
    CHECK(!memcmp(fa, fb, sizeof fa));
    CHECK_EQ(light_top(&a), LIGHT_RADAR_FAST);
    CHECK_EQ(light_top(&b), LIGHT_RADAR_FAST);

    light_init(&a);
    trig(&a, LIGHT_TURN_LEFT, NULL);
    run(&a, 100);
    trig(&a, LIGHT_SHIFT_UP, NULL);
    run(&a, 1000);
    light_stop(&a, LIGHT_TURN_LEFT);                     /* turn done while the shift still queues */
    run(&a, 40);
    CHECK_EQ(light_top(&a), LIGHT_SHIFT_UP);
    light_stop(&a, LIGHT_TURN_LEFT);
    run(&a, 40);
    CHECK_EQ(light_top(&a), LIGHT_SHIFT_UP);

    /* the turn comes back in the same frame its replacement starts: the alert wins, shift is dropped once */
    light_init(&a);
    trig(&a, LIGHT_SHIFT_DOWN, NULL);
    run(&a, 100);
    trig(&a, LIGHT_TURN_RIGHT, NULL);
    light_stop(&a, LIGHT_TURN_RIGHT);
    trig(&a, LIGHT_TURN_RIGHT, NULL);
    run(&a, 20);
    CHECK_EQ(light_top(&a), LIGHT_TURN_RIGHT);
    CHECK(!light_active(&a, LIGHT_SHIFT_DOWN));
}

static void test_output(void)
{
    light_px_t f[LIGHT_NL] = { 0 };
    uint8_t rgb[LIGHT_MAX_PHYS][3];
    f[0] = (light_px_t){ 255, 255, 255, 1 };
    light_output(f, 0, 1, false, rgb);                   /* 6 LEDs: LED 0 is the mean of positions 0 and 1 */
    CHECK_EQ(rgb[0][0], 55);                             /* 255 * 0.5^2.2 = 55.5 */
    CHECK_EQ(rgb[1][0], 0);
    light_output(f, 1, 1, false, rgb);                   /* 12 LEDs */
    CHECK_EQ(rgb[0][0], 255);
    light_output(f, 1, 0.0f, false, rgb);                /* ambient clamps at 0.08 */
    CHECK_EQ(rgb[0][0], 1);                              /* 255 * 0.08^2.2 = 1.0 */
    light_output(f, 1, 1, true, rgb);                    /* night 0.3 */
    CHECK_EQ(rgb[0][0], 18);
    /* the engine goes idle when nothing is queued and the edge is dark */
    light_t l;
    light_init(&l);
    trig(&l, LIGHT_LAP, NULL);
    CHECK(light_step(&l, 20, NULL));
    run(&l, 1000);
    CHECK(!light_step(&l, 20, NULL));
}

/* light.md 10.3 / Q9: with 6 LEDs the centre zone is LEDs 2 and 3. Over 4 s, record each LED's lowest and
 * highest output. Z1 and Z2 light only LED 2 (Z1 breathes, Z2 is steady); data invalid breathes on both;
 * sensor lost pulses yellow on both, dark in between, so none of them rests on a gap or a dotted line. */
typedef struct { int lo[2], hi[2]; uint8_t rgb[3]; } six_t;
static six_t six(int anim, const char *preset)
{
    light_t l;
    uint8_t rgb[LIGHT_MAX_PHYS][3];
    six_t s = { { 255, 255 }, { 0, 0 }, { 0 } };
    light_init(&l);
    trig(&l, anim, preset);
    if (light_anims[anim].layer == LIGHT_L_DATA) run(&l, 2000);   /* past the 800 ms crossfade */
    for (int t = 0; t < 2800; t += 20) {
        light_step(&l, 20, F);
        light_output(F, 0, 1, false, rgb);
        for (int k = 0; k < 2; k++) {
            int v = rgb[2 + k][0] > rgb[2 + k][1] ? rgb[2 + k][0] : rgb[2 + k][1];
            if (v < s.lo[k]) s.lo[k] = v;
            if (v > s.hi[k]) { s.hi[k] = v; if (k == 0) memcpy(s.rgb, rgb[2], 3); }
        }
    }
    return s;
}

static void test_six_leds_q9(void)
{
    six_t z1 = six(LIGHT_HR_ZONE, "Z1"), z2 = six(LIGHT_HR_ZONE, "Z2"), p1 = six(LIGHT_POWER_ZONE, "Z1");
    six_t inv = six(LIGHT_DATA_INVALID, NULL), lost = six(LIGHT_SENSOR_LOST, NULL);
    CHECK(z1.hi[0] > 0 && z1.hi[1] == 0 && z1.hi[0] - z1.lo[0] >= 3);   /* left half, breathing */
    CHECK(z2.hi[0] > 0 && z2.hi[1] == 0 && z2.hi[0] - z2.lo[0] <= 1);   /* left half, steady */
    CHECK(!memcmp(&z1, &p1, sizeof z1));                                 /* power Z1 looks like heart-rate Z1 */
    CHECK(z1.rgb[2] > 0 && z2.rgb[2] > z2.rgb[0]);                       /* white vs blue */
    CHECK(inv.hi[1] > 0 && inv.hi[0] == inv.hi[1] && inv.lo[0] == inv.lo[1] && inv.hi[0] > inv.lo[0]);
    CHECK(lost.hi[0] == lost.hi[1] && lost.lo[0] == 0 && lost.lo[1] == 0);
    CHECK(lost.rgb[0] > 0 && lost.rgb[1] > 0 && lost.rgb[2] == 0);       /* yellow */
    /* no gap at 12 LEDs either: the four centre positions rise and fall together */
    light_t l;
    light_init(&l);
    trig(&l, LIGHT_SENSOR_LOST, NULL);
    bool even = true;
    for (int t = 0; t < 2800; t += 20) {
        light_step(&l, 20, F);
        for (int i = 5; i < 8; i++) even &= fabsf(F[i].v - F[4].v) < 1e-4f;
    }
    CHECK(even);
}

int main(void)
{
    RUN(test_builtin_pass_safety);
    RUN(test_render_turn);
    RUN(test_turn_drops_shift);
    RUN(test_alert_ranks);
    RUN(test_preempt_kinds);
    RUN(test_retrigger_and_layers);
    RUN(test_data_crossfade);
    RUN(test_interleave);
    RUN(test_output);
    RUN(test_six_leds_q9);
    return DONE();
}
