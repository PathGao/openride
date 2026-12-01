/* Ambient light: schedule, smoothing, the tunnel edges with hysteresis, and the two mappings. */
#include "check.h"
#include "als.h"

static void schedule_and_edges(void)
{
    als_t a;
    uint32_t t = 0;
    als_init(&a);
    CHECK(als_due(&a, 0));
    CHECK_EQ(als_feed(&a, 20000, t), ALS_EV_NONE);           /* first reading: state only */
    CHECK(!als_due(&a, t + 1999));
    CHECK(als_due(&a, t + 2000));
    CHECK_EQ(als_feed(&a, 50, t += 2000), ALS_EV_NONE);      /* one dark reading (a shadow): no edge */
    CHECK_EQ(als_feed(&a, 20000, t += 2000), ALS_EV_NONE);
    als_event_t e = ALS_EV_NONE;
    int n = 0;
    while (e == ALS_EV_NONE && n < 10) { e = als_feed(&a, 50, t += 2000); n++; }   /* into a tunnel */
    CHECK_EQ(e, ALS_EV_DARK);
    CHECK(n <= 3);
    for (int i = 0; i < 5; i++) CHECK_EQ(als_feed(&a, 600, t += 2000), ALS_EV_NONE);   /* between the thresholds */
    e = ALS_EV_NONE;
    for (n = 0; e == ALS_EV_NONE && n < 10; n++) e = als_feed(&a, 20000, t += 2000);
    CHECK_EQ(e, ALS_EV_BRIGHT);
    CHECK_EQ(als_feed(&a, 20000, t += 2000), ALS_EV_NONE);   /* once */
}

/* A sensor that does not answer is asked once a period: every attempt blanks the light edge. */
static void failed_read_waits(void)
{
    als_t a;
    als_init(&a);
    CHECK(als_due(&a, 100));
    CHECK(!als_due(&a, 120));
    CHECK(!als_due(&a, 2099));
    CHECK(als_due(&a, 2100));
}

static void mappings(void)
{
    als_t a;
    als_init(&a);
    CHECK_NEAR(als_light_scale(&a), 1, 1e-6);
    CHECK_EQ(als_backlight_pct(&a), 100);
    als_feed(&a, 0, 0);
    CHECK_NEAR(als_light_scale(&a), 0.08, 1e-3);
    CHECK_EQ(als_backlight_pct(&a), 20);
    als_init(&a);
    als_feed(&a, 100000, 0);
    CHECK_NEAR(als_light_scale(&a), 1, 1e-6);
    als_init(&a);
    als_feed(&a, 173, 0);                                    /* half way on the log scale */
    CHECK_NEAR(als_light_scale(&a), 0.54, 0.01);
}

int main(void)
{
    RUN(schedule_and_edges); RUN(failed_read_waits); RUN(mappings);
    return DONE();
}
