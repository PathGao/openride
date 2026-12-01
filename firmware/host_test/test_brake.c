/* IMU brake detection: a firm stop starts and ends once; a pothole, rolling and walking pace do not. */
#include "check.h"
#include "brake.h"

static brake_t b;
static uint32_t now;
static int starts, ends;
static void ride(float a, float v, uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += 10) {
        now += 10;
        brake_edge_t e = brake_feed(&b, a, v, now);
        starts += e == BRAKE_START; ends += e == BRAKE_END;
    }
}
static void reset(void) { brake_init(&b); now = 0; starts = ends = 0; }

static void firm_stop(void)
{
    reset();
    ride(0, 8, 1000);
    ride(-4, 8, 140);
    CHECK_EQ(starts, 0);                                    /* filter + 150 ms */
    ride(-4, 7, 300);
    CHECK_EQ(starts, 1);
    CHECK(b.active);
    ride(-5, 5, 500);
    CHECK_EQ(brake_level(&b), 50);                          /* peak 5 m/s^2 */
    ride(-0.2f, 4, 250);
    CHECK_EQ(ends, 0);
    ride(-0.2f, 4, 300);
    CHECK_EQ(ends, 1);
    CHECK_EQ(starts, 1);
}

static void not_braking(void)
{
    reset();
    for (int i = 0; i < 20; i++) { ride(-6, 8, 60); ride(3, 8, 60); }   /* rough road */
    CHECK_EQ(starts, 0);
    reset();
    ride(-0.8f, 8, 5000);                                   /* wind and a slight climb */
    CHECK_EQ(starts, 0);
    reset();
    ride(-4, 2, 2000);                                      /* walking pace */
    CHECK_EQ(starts, 0);
}

static void stops_to_zero(void)
{
    reset();
    ride(-4, 6, 500);
    CHECK_EQ(starts, 1);
    ride(-4, 0.5f, 20);                                     /* stopped: ends at once */
    CHECK_EQ(ends, 1);
}

int main(void)
{
    RUN(firm_stop); RUN(not_braking); RUN(stops_to_zero);
    return DONE();
}
