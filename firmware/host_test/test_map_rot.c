#include "check.h"
#include "map_rot.h"

static void first_frame_takes_the_heading(void)
{
    map_rot_t r = { 0 };
    CHECK(map_rot_step(&r, 1000, 42, false, false));
    CHECK_NEAR(r.up_deg, 42, 1e-6);
    CHECK(!map_rot_step(&r, 1016, 42, false, false));   /* nothing changed: pan the cached view */
}

/* Guard: no second rotation within MAP_ROT_MIN_MS, however far the heading turned. */
static void turn_waits_for_the_interval(void)
{
    map_rot_t r = { 0 };
    map_rot_step(&r, 1000, 0, false, false);
    CHECK(!map_rot_step(&r, 1000 + MAP_ROT_MIN_MS - 1, 30, false, false));
    CHECK_NEAR(r.up_deg, 0, 1e-6);
    CHECK(map_rot_step(&r, 1000 + MAP_ROT_MIN_MS, 30, false, false));
    CHECK_NEAR(r.up_deg, 30, 1e-6);
}

/* Guard: below MAP_ROT_STEP_DEG the view is not rotated again, across north too. */
static void small_change_is_ignored(void)
{
    map_rot_t r = { 0 };
    map_rot_step(&r, 1000, 359.5f, false, false);
    CHECK(!map_rot_step(&r, 5000, 0.3f, false, false));          /* 0.8 deg */
    CHECK(map_rot_step(&r, 5000, 1.0f, false, false));           /* 1.5 deg */
    CHECK_NEAR(r.up_deg, 1.0, 1e-6);
}

/* Out of margin or a new source rebuild the view at once, and a rebuild rotates anyway, so it takes the heading too.
 * Holding the angle there restarted the interval at every rebuild: past the margin every second (fast, zoomed in),
 * the view never turned. */
static void margin_and_source_take_the_heading(void)
{
    map_rot_t r = { 0 };
    map_rot_step(&r, 1000, 10, false, false);
    CHECK(map_rot_step(&r, 1500, 40, false, true));
    CHECK_NEAR(r.up_deg, 40, 1e-6);
    CHECK(map_rot_step(&r, 2000, 70, true, false));
    CHECK_NEAR(r.up_deg, 70, 1e-6);
    CHECK(!map_rot_step(&r, 2000 + MAP_ROT_MIN_MS - 1, 100, false, false));   /* the interval counts from the last one */
}

/* Switching north up / heading up must not wait: reset, and the next frame takes the new angle. */
static void reset_takes_the_new_angle(void)
{
    map_rot_t r = { 0 };
    map_rot_step(&r, 1000, 0, false, false);
    map_rot_reset(&r);
    CHECK(map_rot_step(&r, 1100, 75, false, false));
    CHECK_NEAR(r.up_deg, 75, 1e-6);
}

int main(void)
{
    RUN(first_frame_takes_the_heading);
    RUN(turn_waits_for_the_interval);
    RUN(small_change_is_ignored);
    RUN(margin_and_source_take_the_heading);
    RUN(reset_takes_the_new_angle);
    return DONE();
}
