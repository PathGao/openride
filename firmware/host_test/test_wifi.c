/* core/wifi: FIRMWARE §8.3 state x event, the ride-time refusal, and the interleavings with a ride. */
#include <stdlib.h>
#include "check.h"
#include "wifi.h"

static wifi_t w;
static bool ev(wifi_ev_type_t t) { wifi_ev_t e = { .type = t, .gen = w.gen }; return wifi_step(&w, &e); }
static bool req(uint8_t jobs, bool riding) { wifi_ev_t e = { WIFI_EV_REQUEST, jobs, riding, false, 0 }; return wifi_step(&w, &e); }
static bool done(uint8_t job, bool ok, uint32_t gen) { wifi_ev_t e = { WIFI_EV_DONE, job, false, ok, gen }; return wifi_step(&w, &e); }
static bool ready(uint32_t gen) { wifi_ev_t e = { .type = WIFI_EV_READY, .gen = gen }; return wifi_step(&w, &e); }

static void row_off(void)
{
    wifi_init(&w);
    CHECK(ev(WIFI_EV_RIDE_START) && w.state == WIFI_OFF);
    CHECK(ev(WIFI_EV_RIDE_END) && w.state == WIFI_OFF);
    CHECK(ready(w.gen) && w.state == WIFI_OFF);                   /* nothing powered: nothing to answer */
    CHECK(req(0, false) && w.state == WIFI_OFF);                  /* no job, no power */
    CHECK(req(WIFI_JOB_MAP, false) && w.state == WIFI_STARTING && w.gen == 1 && wifi_power(&w));
}

/* Refusal: a sync asked for during a ride does not switch Wi-Fi on, it waits for the end of the ride. */
static void request_while_riding_queues(void)
{
    wifi_init(&w);
    CHECK(req(WIFI_JOB_UPLOAD, true) && w.state == WIFI_QUEUED);
    CHECK(!wifi_power(&w) && wifi_gnss_allowed(&w));
    CHECK(req(WIFI_JOB_MAP, true) && w.state == WIFI_QUEUED && w.jobs == (WIFI_JOB_UPLOAD | WIFI_JOB_MAP));
    CHECK(ev(WIFI_EV_RIDE_START) && w.state == WIFI_QUEUED && !wifi_power(&w));
    CHECK(ev(WIFI_EV_RIDE_END) && w.state == WIFI_STARTING && wifi_power(&w) && !wifi_gnss_allowed(&w));
}

/* Interleaving: the rec snapshot already says riding while RIDE_START has not reached Wi-Fi yet. The request is kept
 * and Wi-Fi still goes off. */
static void ride_request_before_ride_start(void)
{
    wifi_init(&w);
    req(WIFI_JOB_MAP, false);
    ready(w.gen);
    CHECK(w.state == WIFI_ACTIVE);
    CHECK(req(WIFI_JOB_UPLOAD, true) && w.state == WIFI_QUEUED && !wifi_power(&w) && wifi_gnss_allowed(&w));
    CHECK(w.jobs == (WIFI_JOB_MAP | WIFI_JOB_UPLOAD) && w.running == 0);
    CHECK(ev(WIFI_EV_RIDE_START) && w.state == WIFI_QUEUED);
    CHECK(ev(WIFI_EV_RIDE_END) && w.state == WIFI_STARTING);
}

static void row_queued_lost_ride_end(void)
{
    wifi_init(&w);
    req(WIFI_JOB_MAP, true);
    CHECK(req(WIFI_JOB_UPLOAD, false) && w.state == WIFI_STARTING);   /* not riding any more: go */
}

static void row_starting_active(void)
{
    wifi_init(&w);
    req(WIFI_JOB_MAP | WIFI_JOB_UPLOAD, false);
    CHECK(done(WIFI_JOB_MAP, true, w.gen) && w.state == WIFI_STARTING && w.jobs == (WIFI_JOB_MAP | WIFI_JOB_UPLOAD));
    CHECK(ready(w.gen) && w.state == WIFI_ACTIVE && w.running == WIFI_JOB_MAP);
    CHECK(ready(w.gen) && w.running == WIFI_JOB_MAP);              /* second READY changes nothing */
    CHECK(req(WIFI_JOB_OTA, false) && w.jobs == WIFI_JOB_ALL && w.running == WIFI_JOB_MAP);
    CHECK(done(WIFI_JOB_UPLOAD, true, w.gen) && w.running == WIFI_JOB_MAP && w.jobs == WIFI_JOB_ALL);   /* not the running one */
    CHECK(done(WIFI_JOB_MAP, false, w.gen) && w.running == WIFI_JOB_UPLOAD);
    CHECK(done(WIFI_JOB_UPLOAD, true, w.gen) && w.running == WIFI_JOB_OTA);
    CHECK(done(WIFI_JOB_OTA, true, w.gen) && w.state == WIFI_OFF && !wifi_power(&w) && !w.jobs);
    CHECK_EQ(wifi_take_failed(&w), WIFI_JOB_MAP);
    CHECK_EQ(wifi_take_failed(&w), 0);
    CHECK(ev(WIFI_EV_RIDE_END) && w.state == WIFI_OFF);
}

static void failed_drops_jobs(void)
{
    wifi_init(&w);
    req(WIFI_JOB_MAP | WIFI_JOB_UPLOAD, false);
    CHECK(ev(WIFI_EV_FAILED) && w.state == WIFI_OFF && !w.jobs && wifi_gnss_allowed(&w));
    CHECK_EQ(wifi_take_failed(&w), WIFI_JOB_MAP | WIFI_JOB_UPLOAD);
}

/* Interleaving: Wi-Fi working when a ride starts. Wi-Fi goes off before GNSS may come on, the jobs (the running one
 * too) wait, and the coprocessor's late answers of that power-on are dropped. */
static void ride_starts_during_wifi(void)
{
    wifi_init(&w);
    req(WIFI_JOB_MAP | WIFI_JOB_UPLOAD, false);
    uint32_t g1 = w.gen;
    ready(g1);
    CHECK(w.running == WIFI_JOB_MAP && !wifi_gnss_allowed(&w));
    CHECK(ev(WIFI_EV_RIDE_START) && w.state == WIFI_QUEUED);
    CHECK(!wifi_power(&w) && wifi_gnss_allowed(&w));
    CHECK(w.jobs == (WIFI_JOB_MAP | WIFI_JOB_UPLOAD) && w.running == 0);
    CHECK(done(WIFI_JOB_MAP, true, g1) && w.jobs == (WIFI_JOB_MAP | WIFI_JOB_UPLOAD) && !wifi_power(&w));
    CHECK(ready(g1) && w.state == WIFI_QUEUED);
    CHECK(ev(WIFI_EV_RIDE_END) && w.state == WIFI_STARTING && w.gen == g1 + 1);
    CHECK(done(WIFI_JOB_MAP, true, g1) && w.jobs == (WIFI_JOB_MAP | WIFI_JOB_UPLOAD));   /* old gen, still dropped */
    CHECK(ready(g1) && w.state == WIFI_STARTING);
    CHECK(ready(g1 + 1) && w.state == WIFI_ACTIVE && w.running == WIFI_JOB_MAP);         /* the cut job runs again */
}

/* Same while still booting: READY of the parked power-on arrives after the ride began. */
static void ride_starts_while_starting(void)
{
    wifi_init(&w);
    req(WIFI_JOB_UPLOAD, false);
    uint32_t g1 = w.gen;
    CHECK(ev(WIFI_EV_RIDE_START) && w.state == WIFI_QUEUED && wifi_gnss_allowed(&w));
    CHECK(ready(g1) && w.state == WIFI_QUEUED && !wifi_power(&w));
}

/* The exclusion holds after any order of any events: never Wi-Fi on together with GNSS allowed, never Wi-Fi on
 * during a ride. */
static void exclusion_holds_for_any_order(void)
{
    srand(7);
    for (int run = 0; run < 2000; run++) {
        wifi_init(&w);
        bool riding = false;
        for (int i = 0; i < 40; i++) {
            wifi_ev_t e = { (wifi_ev_type_t)(rand() % 6), (uint8_t)(1u << (rand() % 3)), riding, rand() % 2,
                            w.gen - (uint32_t)(rand() % 2) };
            if (e.type == WIFI_EV_RIDE_START) riding = true;
            if (e.type == WIFI_EV_RIDE_END) riding = false;
            wifi_step(&w, &e);
            if (wifi_power(&w) && wifi_gnss_allowed(&w)) { CHECK(0); return; }
            if (riding && wifi_power(&w)) { CHECK(0); return; }
        }
    }
    CHECK(1);
}

int main(void)
{
    RUN(row_off);
    RUN(request_while_riding_queues);
    RUN(row_queued_lost_ride_end);
    RUN(ride_request_before_ride_start);
    RUN(row_starting_active);
    RUN(failed_drops_jobs);
    RUN(ride_starts_during_wifi);
    RUN(ride_starts_while_starting);
    RUN(exclusion_holds_for_any_order);
    return DONE();
}
