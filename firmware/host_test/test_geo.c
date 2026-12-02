#include "check.h"
#include "geo.h"

static void distance(void)
{
    geo_pt_t a = { 39.9, 116.4 };
    geo_pt_t n = geo_offset(a, 1000, 0), e = geo_offset(a, 0, 1000);
    CHECK_NEAR(geo_dist_m(a, n), 1000, 0.5);
    CHECK_NEAR(geo_dist_m(a, e), 1000, 0.5);
}

static void match_and_along(void)
{
    geo_pt_t o = { 30.0, 120.0 };
    geo_pt_t pts[3] = { o, geo_offset(o, 0, 500), geo_offset(o, 500, 500) };   /* east 500, then north 500 */
    route_t r = { pts, 3 };
    geo_match_t m;
    CHECK_EQ(geo_match(&r, geo_offset(o, 20, 200), &m), 0);
    CHECK_NEAR(m.off_m, 20, 0.5);
    CHECK_NEAR(m.along_m, 200, 0.5);
    CHECK_NEAR(m.total_m, 1000, 1);
    CHECK_NEAR(m.bearing_deg, 90, 0.1);
    geo_match(&r, geo_offset(o, 300, 530), &m);
    CHECK_NEAR(m.off_m, 30, 0.5);
    CHECK_NEAR(m.along_m, 800, 0.5);
    CHECK_NEAR(m.bearing_deg, 0, 0.1);
    double brg;
    CHECK_NEAR(geo_dist_m(geo_along(&r, 750, &brg), geo_offset(o, 250, 500)), 0, 0.5);
    CHECK_NEAR(brg, 0, 0.1);
    CHECK_NEAR(geo_dist_m(geo_along(&r, 5000, NULL), pts[2]), 0, 0.5);         /* clamped to the end */
    route_t one = { pts, 1 };
    CHECK_EQ(geo_match(&one, o, &m), -1);
}

/* A loop back to its start: near the finish the last leg and the first leg are both a few metres away. */
static void match_near_on_loop(void)
{
    geo_pt_t o = { 30.0, 120.0 };
    geo_pt_t pts[5] = { o, geo_offset(o, 0, 2000), geo_offset(o, 2000, 2000), geo_offset(o, 2000, 0), o };
    route_t r = { pts, 5 };
    geo_pt_t p = geo_offset(o, 5, 15);   /* 15 m off the last leg, 5 m off the first */
    geo_match_t m;
    geo_match(&r, p, &m);
    CHECK_NEAR(m.along_m, 15, 0.5);      /* without a hint the nearest is the start */
    CHECK_EQ(geo_match_near(&r, p, 7960, &m), 0);
    CHECK_NEAR(m.along_m, 7995, 0.5);
    CHECK_NEAR(m.off_m, 15, 0.5);
    CHECK_NEAR(m.total_m, 8000, 1);
    /* no hint: same as geo_match */
    CHECK_EQ(geo_match_near(&r, p, -1, &m), 0);
    CHECK_NEAR(m.along_m, 15, 0.5);
    /* far from the window (the rider took a shortcut): found again anywhere on the route */
    CHECK_EQ(geo_match_near(&r, geo_offset(o, 1000, 0), 100, &m), 0);
    CHECK_NEAR(m.along_m, 7000, 0.5);
    CHECK_NEAR(m.off_m, 0, 0.5);
    /* the window clips inside a segment: 150 m back from the hint, not the whole first leg */
    CHECK_EQ(geo_match_near(&r, geo_offset(o, 0, 300), 600, &m), 0);
    CHECK_NEAR(m.along_m, 450, 0.5);
    route_t one = { pts, 1 };
    CHECK_EQ(geo_match_near(&one, o, 0, &m), -1);
}

int main(void)
{
    RUN(distance);
    RUN(match_and_along);
    RUN(match_near_on_loop);
    return DONE();
}
