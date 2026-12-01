/* core/power: the critical-voltage shutdown, and that it saves the ride before the power goes (R2). */
#include "check.h"
#include "power.h"
#include "rec.h"

static void dips_do_not_count(void)
{
    power_t p = { 0 };
    for (int i = 0; i < 20; i++) {
        CHECK(!power_reading(&p, 3300, true));                     /* speaker on */
        CHECK(!power_reading(&p, 3700, true));
    }
    CHECK(!power_reading(&p, 0, true) && !power_reading(&p, 0, true) && !power_reading(&p, 0, true));   /* no gauge */
}

static void sustained_low_fires_once(void)
{
    power_t p = { 0 };
    CHECK(!power_reading(&p, 3390, true));
    CHECK(!power_reading(&p, 3380, true));
    CHECK(power_reading(&p, 3370, true));
    for (int i = 0; i < 5; i++) CHECK(!power_reading(&p, 3300, true));
    CHECK(!power_reading(&p, 3300, false));                        /* plugged in: re-armed */
    CHECK(!power_reading(&p, 3300, true) && !power_reading(&p, 3300, true));
    CHECK(power_reading(&p, 3300, true));
}

/* While recording: the shutdown saves and closes the FIT file first, and only the save's end powers off. */
static void shutdown_saves_first(void)
{
    rec_t r;
    rec_actions_t a;
    power_t p = { 0 };
    rec_init(&r);
    rec_step(&r, REC_EV_K4_SHORT, &a);
    bool fire = false;
    for (int i = 0; i < 3; i++) fire = power_reading(&p, 3350, true);
    CHECK(fire);
    CHECK(rec_step(&r, REC_EV_POWER_OFF, &a) && a.save && !a.power_off && r.state == REC_SAVING);
    CHECK(rec_step(&r, REC_EV_SAVED, &a) && a.power_off);
}

int main(void)
{
    RUN(dips_do_not_count);
    RUN(sustained_low_fires_once);
    RUN(shutdown_saves_first);
    return DONE();
}
