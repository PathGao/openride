/* core/copro: a stuck coprocessor is reset alone, then power-cycled alone, then given up on, while the ride keeps
 * being recorded (R1). */
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "copro.h"
#include "fit.h"
#include "rec.h"

static void ladder(void)
{
    copro_t c;
    copro_init(&c, &copro_gnss_cfg);
    CHECK(!copro_power(&c));
    copro_want(&c, true, 0);
    CHECK(copro_power(&c) && !copro_in_reset(&c));
    for (uint32_t t = 0; t < 10000; t += 1000) { copro_alive(&c, t); copro_tick(&c, t); }
    CHECK_EQ(c.state, CP_UP);
    copro_tick(&c, 12000);                                     /* 3 s quiet */
    CHECK(c.state == CP_RESET && copro_in_reset(&c) && copro_power(&c));
    copro_alive(&c, 12010);                                    /* noise while held in reset does not count */
    copro_tick(&c, 12020);
    CHECK_EQ(c.state, CP_UP);
    copro_tick(&c, 15020);
    CHECK(c.state == CP_CYCLE && !copro_power(&c));
    copro_tick(&c, 15520);
    CHECK(c.state == CP_UP && copro_power(&c));
    copro_tick(&c, 18520);
    CHECK(c.state == CP_FAILED && !copro_power(&c) && c.failed == 1);
    copro_tick(&c, 60000);
    CHECK_EQ(c.state, CP_FAILED);
    copro_want(&c, true, 61000);
    CHECK_EQ(c.state, CP_FAILED);                              /* stays given up while wanted */
    copro_want(&c, false, 62000);
    copro_want(&c, true, 63000);
    CHECK(c.state == CP_UP && c.tries == 0);                   /* switched off and on: a fresh start */
}

static void answer_after_reset_recovers(void)
{
    copro_t c;
    copro_init(&c, &copro_gnss_cfg);
    copro_want(&c, true, 0);
    copro_tick(&c, 3000);
    CHECK_EQ(c.state, CP_RESET);
    copro_tick(&c, 3020);
    copro_alive(&c, 3500);
    CHECK_EQ(c.tries, 0);
    copro_tick(&c, 6000);                                      /* 2.5 s quiet: fine */
    CHECK_EQ(c.state, CP_UP);
}

static void probes(void)
{
    copro_t a, g;
    copro_init(&a, &copro_hub_cfg);
    copro_init(&g, &copro_gnss_cfg);
    copro_want(&a, true, 0);
    copro_want(&g, true, 0);
    CHECK(!copro_probe_due(&a, 1000) && !copro_probe_due(&g, 3000));
    CHECK(copro_probe_due(&a, 2000));
    CHECK(!copro_probe_due(&a, 2500));                         /* once per half silence */
    copro_alive(&a, 2100);                                     /* its answer */
    copro_tick(&a, 4000);
    CHECK_EQ(a.state, CP_UP);
}

/* Ride of 120 s: GNSS stops at 30 s and comes back after its reset, the sensor hub stops at 60 s for good. Each chip is handled on
 * its own, the recording never leaves ACTIVE and gets a record every second (dead reckoning while GNSS is out). */
typedef struct { uint8_t *b; size_t n, cap; } mem_t;
static int mw(void *c, const void *p, size_t n)
{
    mem_t *m = c;
    if (m->n + n > m->cap) { m->cap = (m->n + n) * 2; m->b = realloc(m->b, m->cap); }
    memcpy(m->b + m->n, p, n);
    m->n += n;
    return 0;
}
static int mp(void *c, uint32_t off, const void *p, size_t n) { memcpy(((mem_t *)c)->b + off, p, n); return 0; }

static void ride_goes_on(void)
{
    copro_t gnss, hub;
    copro_init(&gnss, &copro_gnss_cfg);
    copro_init(&hub, &copro_hub_cfg);
    rec_t r;
    rec_actions_t a;
    rec_init(&r);
    rec_step(&r, REC_EV_K4_SHORT, &a);
    mem_t m = { 0 };
    fit_t *e = calloc(1, sizeof *e);
    fit_file_info_t info = { .start_utc_ms = 1764547200000LL, .serial = 1, .product = 1 };
    fit_begin(e, &info, (fit_sink_t){ mw, mp, &m, NULL });
    copro_want(&gnss, true, 0);
    copro_want(&hub, true, 0);
    int records = 0, gnss_resets = 0, hub_cycles = 0, dr = 0;
    bool gnss_dead = false;
    for (uint32_t t = 0; t < 120000; t += 100) {
        if (t == 30000) gnss_dead = true;
        if (copro_in_reset(&gnss)) gnss_dead = false;          /* the reset frees it */
        bool gnss_talks = copro_power(&gnss) && !copro_in_reset(&gnss) && !gnss_dead;
        if (gnss_talks && t % 1000 == 0) copro_alive(&gnss, t);
        if (copro_probe_due(&hub, t) && t < 60000) copro_alive(&hub, t + 50);
        copro_state_t gs = gnss.state, as = hub.state;
        copro_tick(&gnss, t);
        copro_tick(&hub, t);
        gnss_resets += gs != CP_RESET && gnss.state == CP_RESET;
        hub_cycles += as != CP_CYCLE && hub.state == CP_CYCLE;
        if (t % 1000 == 0) {
            snap_pos_t p = { .utc_ms = info.start_utc_ms + t, .state = gnss_talks ? FUS_GNSS : FUS_DR, .speed_mps = 8,
                             .dist_m = t / 125 };
            dr += !gnss_talks;
            if (fit_record(e, &p, NULL, NULL, 0) == 0) records++;
        }
        CHECK_EQ(r.state, REC_ACTIVE);
    }
    CHECK_EQ(records, 120);
    CHECK_EQ(gnss_resets, 1);
    CHECK_EQ(gnss.state, CP_UP);
    CHECK(gnss.tries == 0 && dr >= 3);
    CHECK_EQ(hub_cycles, 1);
    CHECK_EQ(hub.state, CP_FAILED);
    CHECK_EQ(fit_end(e), 0);
    free(e);
    free(m.b);
}

int main(void)
{
    RUN(ladder);
    RUN(answer_after_reset_recovers);
    RUN(probes);
    RUN(ride_goes_on);
    return DONE();
}
