/* FIRMWARE §7.2: state x event cells, one test per guard, and synthetic tunnel rides
 * (no phone recording of a tunnel exists yet; RECORDING.md replays replace these when one does). */
#include <string.h>
#include "check.h"
#include "fusion.h"
#include "proto/openride/link/live.pb.h"
#include "replay.h"
#include "tunnel_ride.h"

#define PI 3.14159265358979323846
static const geo_pt_t O = { 30.25, 120.15 };
static fusion_t f;

static nmea_fix_t fix(uint32_t t, geo_pt_t p, float v, float course, bool good)
{
    nmea_fix_t x = { .mono_ms = t, .utc_ms = 1764547200000LL + t, .valid = good, .lat = p.lat, .lon = p.lon,
                     .alt_m = 10, .alt_valid = good, .speed_mps = v, .course_deg = course,
                     .hdop = good ? 0.9f : 99.0f, .sats = good ? 12 : 0, .cn0_avg = good ? 40.0f : 0 };
    return x;
}

static void good(uint32_t t, geo_pt_t p) { nmea_fix_t x = fix(t, p, 8, 90, true); fusion_on_gnss(&f, &x); }
static void bad(uint32_t t) { nmea_fix_t x = fix(t, O, 0, 0, false); fusion_on_gnss(&f, &x); }

static uint32_t to_gnss(void)
{
    fusion_init(&f, NULL);
    for (uint32_t t = 1000; t <= 3000; t += 1000) good(t, O);
    return 3000;
}

static uint32_t to_dr(void)
{
    uint32_t t = to_gnss();
    bad(t + 1000);
    bad(t + 2000);
    bad(t + 3000);
    return t + 3000;
}

static void no_fix_needs_n_good(void)
{
    fusion_init(&f, NULL);
    good(1000, O);
    good(2000, O);
    CHECK_EQ(f.state, FUS_NO_FIX);
    bad(3000);                                   /* B resets the count */
    good(4000, O);
    good(5000, O);
    CHECK_EQ(f.state, FUS_NO_FIX);
    good(6000, O);
    CHECK_EQ(f.state, FUS_GNSS);
    snap_pos_t s;
    CHECK_EQ(fusion_get(&f, &s), FUS_GNSS);
    CHECK_NEAR(s.lat, O.lat, 1e-9);
}

static void phone_in_and_out(void)
{
    fusion_init(&f, NULL);
    phone_loc_t p = { .mono_ms = 100, .lat = O.lat, .lon = O.lon, .hacc_m = 15 };
    fusion_on_phone(&f, &p);
    CHECK_EQ(f.state, FUS_PHONE);
    fusion_on_phone(&f, NULL);
    CHECK_EQ(f.state, FUS_NO_FIX);
    fusion_on_phone(&f, &p);
    fusion_tick(&f, 5099);
    CHECK_EQ(f.state, FUS_PHONE);
    fusion_tick(&f, 5100);                       /* H: 5 s without an update */
    CHECK_EQ(f.state, FUS_NO_FIX);
    snap_pos_t s;
    fusion_get(&f, &s);
    CHECK_EQ(s.state, FUS_NO_FIX);
}

/* Guard: PHONE -> GNSS directly, never REJOIN. */
static void phone_to_gnss_direct(void)
{
    fusion_init(&f, NULL);
    phone_loc_t p = { .mono_ms = 0, .lat = O.lat, .lon = O.lon, .hacc_m = 15 };
    fusion_on_phone(&f, &p);
    good(500, geo_offset(O, 100, 0));
    good(1000, geo_offset(O, 100, 0));
    CHECK_EQ(f.state, FUS_PHONE);
    good(1500, geo_offset(O, 100, 0));
    CHECK_EQ(f.state, FUS_GNSS);
    CHECK_EQ((int)f.dist_m, 0);                  /* the jump is not ridden distance */
}

static void gnss_holds_then_dr(void)
{
    uint32_t t = to_gnss();
    bad(t + 1000);
    CHECK_EQ(f.state, FUS_GNSS);                 /* B: hold the last position, start timing */
    bad(t + 2000);
    CHECK_EQ(f.state, FUS_GNSS);
    bad(t + 3000);
    CHECK_EQ(f.state, FUS_DR);                   /* C after 2 s */
}

static void silence_counts_as_bad(void)
{
    uint32_t t = to_gnss();
    fusion_tick(&f, t + 1000);
    CHECK_EQ(f.state, FUS_GNSS);                 /* on-time 1 Hz epoch is not a gap */
    fusion_tick(&f, t + 1600);                   /* B: the epoch due at t + 1000 is missing */
    fusion_tick(&f, t + 2999);
    CHECK_EQ(f.state, FUS_GNSS);
    fusion_tick(&f, t + 3000);                   /* C 2 s after the missing epoch was due, same as bad epochs */
    CHECK_EQ(f.state, FUS_DR);
}

/* Guard: GNSS never enters REJOIN; only DR does. */
static void gnss_good_stays_gnss(void)
{
    uint32_t t = to_gnss();
    for (int i = 1; i <= 10; i++) good(t + 1000u * i, O);
    CHECK_EQ(f.state, FUS_GNSS);
}

static void dr_rejoin_then_gnss(void)
{
    uint32_t t = to_dr();
    good(t + 1000, O);
    good(t + 2000, O);
    CHECK_EQ(f.state, FUS_DR);
    good(t + 3000, O);
    CHECK_EQ(f.state, FUS_REJOIN);
    good(t + 4000, O);
    good(t + 5000, O);
    CHECK_EQ(f.state, FUS_REJOIN);
    good(t + 6000, O);                           /* E after rejoin_ms */
    CHECK_EQ(f.state, FUS_GNSS);
}

static void rejoin_bad_back_to_dr(void)
{
    uint32_t t = to_dr();
    for (int i = 1; i <= 3; i++) good(t + 1000u * i, O);
    CHECK_EQ(f.state, FUS_REJOIN);
    bad(t + 4000);
    CHECK_EQ(f.state, FUS_DR);
}

static void rejoin_diverge_back_to_dr(void)
{
    uint32_t t = to_dr();
    for (int i = 1; i <= 3; i++) good(t + 1000u * i, O);
    good(t + 4000, geo_offset(O, 200, 0));       /* F: 200 m away from the reckoned position */
    CHECK_EQ(f.state, FUS_DR);
    CHECK_EQ(f.good_count, 0);                   /* recount from zero */
}

static void ride_dr(uint32_t *t, double metres, float v)
{
    /* wheel revolutions at speed v, 1 Hz notifications, heading east (gyro still) */
    static double revs = 0;
    for (double done = 0; done < metres; done += v) {
        *t += 1000;
        bad(*t);
        revs += v / 2.105;
        fusion_on_wheel(&f, (uint32_t)revs, (uint16_t)(uint32_t)(*t * 1.024));
        fusion_tick(&f, *t);
    }
}

/* Guard: DR without a route goes to DR_LOST after 5 km; DR_LOST jumps to GNSS without REJOIN. */
static void dr_lost_then_gnss_direct(void)
{
    uint32_t t = to_dr();
    fusion_on_wheel(&f, 0, 0);
    ride_dr(&t, 5200, 10);
    CHECK_EQ(f.state, FUS_DR_LOST);
    snap_pos_t s;
    fusion_get(&f, &s);
    CHECK(s.hacc_m > 100);                       /* error bound reported */
    for (int i = 1; i <= 3; i++) good(t + 1000u * i, O);
    CHECK_EQ(f.state, FUS_GNSS);
}

static void dr_with_route_has_no_limit(void)
{
    geo_pt_t pts[2] = { O, geo_offset(O, 0, 20000) };
    route_t r = { pts, 2 };
    fusion_init(&f, NULL);
    fusion_set_route(&f, &r);
    for (uint32_t t = 1000; t <= 3000; t += 1000) good(t, O);
    uint32_t t = 3000;
    bad(t + 1000); bad(t + 2000); bad(t + 3000);
    t += 3000;
    CHECK(f.on_route);
    fusion_on_wheel(&f, 0, 0);
    ride_dr(&t, 6000, 10);
    CHECK_EQ(f.state, FUS_DR);
}

/* A tunnel just before a loop's finish: reckoning joins the route at the finish, not at the start a few metres
 * away, which would send it around the whole loop again. */
static void dr_on_loop_joins_at_progress(void)
{
    geo_pt_t pts[5] = { O, geo_offset(O, 0, 2000), geo_offset(O, 2000, 2000), geo_offset(O, 2000, 0), O };
    route_t r = { pts, 5 };
    fusion_init(&f, NULL);
    fusion_set_route(&f, &r);
    uint32_t t = 0;
    for (double s = 7900; s < 7990; s += 8) {       /* riding south on the last leg */
        t += 1000;
        nmea_fix_t x = fix(t, geo_offset(O, 8000 - s, 0), 8, 180, true);
        fusion_on_gnss(&f, &x);
    }
    nmea_fix_t x = fix(t += 1000, geo_offset(O, 5, 15), 8, 180, true);   /* 5 m off the first leg, 15 m off this one */
    fusion_on_gnss(&f, &x);
    CHECK_EQ(f.state, FUS_GNSS);
    bad(t + 1000); bad(t + 2000); bad(t + 3000);
    CHECK(f.on_route);
    CHECK(f.route_along_m > 7900);
}

/* Reckoning overshot by 300 m: back on GNSS the rider is on the route behind the hint's window. The hint follows
 * the fix instead of waiting until the rider reaches the window. */
static void hint_follows_fix_behind_window(void)
{
    geo_pt_t pts[2] = { O, geo_offset(O, 0, 10000) };
    route_t r = { pts, 2 };
    fusion_init(&f, NULL);
    fusion_set_route(&f, &r);
    for (uint32_t t = 1000; t <= 3000; t += 1000) good(t, geo_offset(O, 0, 2700));
    CHECK_EQ(f.state, FUS_GNSS);
    f.route_hint_m = 3000;
    good(4000, geo_offset(O, 0, 2708));
    CHECK_NEAR(f.route_hint_m, 2708, 1);
}

/* Q7: the limit is waived only while reckoning along the route; a route we are not on does not count. */
static void dr_off_route_has_limit(void)
{
    geo_pt_t pts[2] = { geo_offset(O, 500, 0), geo_offset(O, 500, 20000) };   /* 500 m away */
    route_t r = { pts, 2 };
    fusion_init(&f, NULL);
    fusion_set_route(&f, &r);
    for (uint32_t t = 1000; t <= 3000; t += 1000) good(t, O);
    uint32_t t = 3000;
    bad(t + 1000); bad(t + 2000); bad(t + 3000);
    t += 3000;
    CHECK(!f.on_route);
    fusion_on_wheel(&f, 0, 0);
    ride_dr(&t, 5200, 10);
    CHECK_EQ(f.state, FUS_DR_LOST);
}

static void location_source_projection(void)
{
    CHECK_EQ(fusion_location_source(FUS_NO_FIX), openride_link_LocationSource_LOCATION_SOURCE_UNSPECIFIED);
    CHECK_EQ(fusion_location_source(FUS_PHONE), openride_link_LocationSource_LOCATION_PHONE);
    CHECK_EQ(fusion_location_source(FUS_GNSS), openride_link_LocationSource_LOCATION_GNSS);
    CHECK_EQ(fusion_location_source(FUS_DR), openride_link_LocationSource_LOCATION_DEAD_RECKONING);
    CHECK_EQ(fusion_location_source(FUS_REJOIN), openride_link_LocationSource_LOCATION_FUSED);
    CHECK_EQ(fusion_location_source(FUS_DR_LOST), openride_link_LocationSource_LOCATION_DEAD_RECKONING);
    /* DeviceStatus.gnss_fix: in PHONE a true here stops the phone's updates, H drops to NO_FIX, and it flaps */
    CHECK(!fusion_gnss_fix(FUS_NO_FIX) && !fusion_gnss_fix(FUS_PHONE) && !fusion_gnss_fix(FUS_DR) && !fusion_gnss_fix(FUS_DR_LOST));
    CHECK(fusion_gnss_fix(FUS_GNSS) && fusion_gnss_fix(FUS_REJOIN));
}

/* Guard: a new route in the tunnel ends reckoning along the old one; DR's limits apply again. */
static void route_change_in_dr_ends_route(void)
{
    geo_pt_t pts[2] = { O, geo_offset(O, 0, 20000) }, pts2[2] = { geo_offset(O, 0, -3000), geo_offset(O, 9000, -3000) };
    route_t r = { pts, 2 }, r2 = { pts2, 2 };
    fusion_init(&f, NULL);
    fusion_set_route(&f, &r);
    for (uint32_t t = 1000; t <= 3000; t += 1000) good(t, O);
    uint32_t t = 3000;
    bad(t + 1000); bad(t + 2000); bad(t + 3000);
    t += 3000;
    CHECK(f.on_route);
    fusion_on_wheel(&f, 0, 0);
    ride_dr(&t, 1000, 10);
    geo_pt_t before = f.pos;
    fusion_set_route(&f, &r2);
    CHECK(!f.on_route);
    ride_dr(&t, 10, 10);
    CHECK(geo_dist_m(before, f.pos) < 30);       /* went on from where it was, not along the new route's start */
    ride_dr(&t, 4200, 10);
    CHECK_EQ(f.state, FUS_DR_LOST);
}

/* A wheel sensor that rebooted restarts its count: no jump of the count's difference. */
static void wheel_count_restart_no_jump(void)
{
    uint32_t t = to_dr();
    uint32_t revs = 5000;
    fusion_on_wheel(&f, revs, 0);
    for (int i = 1; i <= 3; i++) { t += 1000; revs += 4; fusion_on_wheel(&f, revs, (uint16_t)(1024 * i)); fusion_tick(&f, t); }
    double d = f.dr_dist_m;
    t += 1000;
    fusion_on_wheel(&f, 2, 100);                 /* restarted */
    fusion_tick(&f, t);
    CHECK(f.dr_dist_m - d < 50);
    t += 1000;
    fusion_on_wheel(&f, 6, 1124);
    fusion_tick(&f, t);
    CHECK_NEAR(f.dr_dist_m - d, 4 * 2.105, 0.5);  /* counting again from the new base */
}

static void dr_lost_phone_if_better(void)
{
    uint32_t t = to_dr();
    fusion_on_wheel(&f, 0, 0);
    ride_dr(&t, 5200, 10);
    CHECK_EQ(f.state, FUS_DR_LOST);
    phone_loc_t p = { .mono_ms = t, .lat = O.lat, .lon = O.lon, .hacc_m = 1e6f };
    fusion_on_phone(&f, &p);
    CHECK_EQ(f.state, FUS_DR_LOST);
    p.hacc_m = 20;
    fusion_on_phone(&f, &p);
    CHECK_EQ(f.state, FUS_PHONE);
}

static void phone_ignored_in_dr_and_gnss(void)
{
    to_dr();
    phone_loc_t p = { .mono_ms = 7000, .lat = O.lat + 0.01, .lon = O.lon, .hacc_m = 5 };
    fusion_on_phone(&f, &p);
    CHECK_EQ(f.state, FUS_DR);
    to_gnss();
    fusion_on_phone(&f, &p);
    CHECK_EQ(f.state, FUS_GNSS);
}

/* Synthetic tunnel ride: truth follows a route at 8 m/s; GNSS drops out for `gap` seconds.
 * IMU at 10 Hz (gravity on z, yaw rate from the truth), wheel and GNSS at 1 Hz. */
static double tunnel(const route_t *r, bool give_route, uint32_t gap_from, uint32_t gap_to, uint32_t end_s, double *max_jump)
{
    const double v = 8, circ = 2.105;
    fusion_init(&f, NULL);
    if (give_route) fusion_set_route(&f, r);
    double revs = 0, worst = 0, prev_brg = 0;
    geo_pt_t last = { 0, 0 };
    *max_jump = 0;
    for (uint32_t ms = 100; ms <= end_s * 1000; ms += 100) {
        double s = v * ms / 1000.0, brg;
        geo_pt_t p = geo_along(r, s, &brg);
        double dh = brg - prev_brg;
        if (dh > 180) dh -= 360;
        if (dh < -180) dh += 360;
        prev_brg = brg;
        imu_sample_t im = { .t_ms = ms, .az = 9.81f, .gz = (float)(-dh * PI / 180.0 / 0.1) };
        fusion_on_imu(&f, &im, 1);
        if (ms % 1000) continue;
        uint32_t sec = ms / 1000;
        revs += v / circ;
        fusion_on_wheel(&f, (uint32_t)revs, (uint16_t)(uint32_t)(ms * 1.024));
        bool ok = sec < gap_from || sec >= gap_to;
        nmea_fix_t x = fix(ms, p, (float)v, (float)brg, ok);
        fusion_on_gnss(&f, &x);
        fusion_tick(&f, ms);
        snap_pos_t o;
        if (fusion_get(&f, &o) == FUS_NO_FIX) continue;
        geo_pt_t cur = { o.lat, o.lon };
        if (last.lat != 0) {
            double j = geo_dist_m(last, cur) - v;
            if (j > *max_jump) *max_jump = j;
        }
        last = cur;
        double e = geo_dist_m(cur, p);
        if (sec > 5 && e > worst) worst = e;
    }
    return worst;
}

static void tunnel_straight(void)
{
    geo_pt_t pts[2] = { O, geo_offset(O, 0, 5000) };
    route_t r = { pts, 2 };
    double jump, err = tunnel(&r, false, 60, 120, 180, &jump);
    CHECK_EQ(f.state, FUS_GNSS);
    CHECK(err < 5);
    CHECK(jump < 10);                            /* no visible jump at entry or exit */
}

static void tunnel_with_bend_on_route(void)
{
    geo_pt_t pts[3] = { O, geo_offset(O, 0, 600), geo_offset(O, 2000, 600) };   /* east 600 m, then north */
    route_t r = { pts, 3 };
    double jump, err = tunnel(&r, true, 40, 160, 220, &jump);
    CHECK_EQ(f.state, FUS_GNSS);
    CHECK(err < 5);
    CHECK(jump < 10);
}

static void tunnel_with_bend_gyro_only(void)
{
    geo_pt_t pts[3] = { O, geo_offset(O, 0, 600), geo_offset(O, 2000, 600) };
    route_t r = { pts, 3 };
    double jump, err = tunnel(&r, false, 40, 160, 220, &jump);
    CHECK_EQ(f.state, FUS_GNSS);
    CHECK(err < 20);                             /* 2D reckoning with a perfect gyro and calibrated wheel */
    CHECK(jump < 15);
}

/* ---- RECORDING.md replays of synthetic tunnel rides (tunnel_ride.c), fed the way the simulator feeds them ---- */

typedef struct { char *p; } cursor_t;
static const char *next_line(void *ctx)
{
    cursor_t *c = ctx;
    if (!c->p || !*c->p) return NULL;
    char *l = c->p, *e = strchr(l, '\n');
    if (e) { *e = 0; c->p = e + 1; } else c->p = l + strlen(l);
    return l;
}

typedef struct {
    double dr_max, exit_err, jump, alt_err;   /* m: worst error while reckoning, at the exit, worst jump, altitude */
    int rejoin_s;                             /* exit to GNSS; -1 never */
    bool lost;                                /* saw DR_LOST */
    fusion_state_t end;
} ride_result_t;

static ride_truth_t truth;
static route_t ridden;                        /* the path of the ride being replayed: the map's road for roads_near */

static ride_result_t ride(const char *name, const ride_spec_t *s, const route_t *route, fusion_roads_fn roads)
{
    ride_out_t o = { 0 };
    ride_write(s, &o, &truth);
    ridden = s->path;
    rcd_meta_t meta;
    rcd_parse_meta(o.meta, &meta);
    cursor_t cur[RCD_KINDS];
    rcd_source_t src[RCD_KINDS];
    int n = 0;
    for (int k = 0; k < RCD_KINDS; k++) {
        if (!o.buf[k]) continue;
        cur[k].p = o.buf[k];
        src[n++] = (rcd_source_t){ .kind = (rcd_kind_t)k, .next_line = next_line, .ctx = &cur[k] };
    }
    static sensors_t sens;
    sensors_init(&sens);
    fusion_init(&f, NULL);
    replay_t rp;
    replay_init(&rp, &meta, &f, &sens);
    if (route) fusion_set_route(&f, route);
    if (roads) fusion_set_roads(&f, roads, NULL);
    ride_result_t r = { .rejoin_s = -1 };
    rcd_event_t ev;
    bool has = rcd_next(src, n, &ev);
    geo_pt_t last = { 0, 0 };
    for (int sec = 1; sec < truth.n; sec++) {
        while (has && ev.t_ns <= RIDE_T0_NS + sec * 1000000000LL) {
            replay_feed(&rp, &ev);
            has = rcd_next(src, n, &ev);
        }
        fusion_tick(&f, (uint32_t)sec * 1000);
        snap_pos_t p;
        fusion_state_t st = fusion_get(&f, &p);
        if (st == FUS_NO_FIX) continue;
        geo_pt_t cur_p = { p.lat, p.lon };
        double e = geo_dist_m(cur_p, truth.pos[sec]);
        bool reckoning = st == FUS_DR || st == FUS_DR_LOST || st == FUS_REJOIN;
        if (reckoning && e > r.dr_max) r.dr_max = e;
        if (truth.tunnel[sec] && sec + 1 < truth.n && !truth.tunnel[sec + 1]) r.exit_err = e;
        if (truth.tunnel[sec] && p.alt_valid && fabs(p.alt_m - truth.alt[sec]) > r.alt_err) r.alt_err = fabs(p.alt_m - truth.alt[sec]);
        if (sec > 10 && last.lat != 0) {
            double j = fabs(geo_dist_m(last, cur_p) - geo_dist_m(truth.pos[sec - 1], truth.pos[sec]));
            if (j > r.jump) r.jump = j;
        }
        last = cur_p;
        r.lost |= st == FUS_DR_LOST;
        if (r.rejoin_s < 0 && truth.exit_s > 0 && sec >= truth.exit_s && st == FUS_GNSS) r.rejoin_s = sec - truth.exit_s;
        r.end = st;
    }
    printf("  %-34s DR max %6.1f m  exit %6.1f m  jump %5.1f m  alt %4.1f m  GNSS %2d s after exit%s\n", name, r.dr_max,
           r.exit_err, r.jump, r.alt_err, r.rejoin_s, r.lost ? "  (DR_LOST)" : "");
    ride_out_free(&o);
    return r;
}

static geo_pt_t path_buf[256];
static route_t path_straight(double len)
{
    ride_path_t p;
    ride_path_start(&p, path_buf, 256, O, 90);
    ride_path_straight(&p, len);
    return (route_t){ path_buf, p.n };
}

static route_t path_bend(void)       /* 800 m east, a 90 deg right bend of 200 m radius, 1500 m south */
{
    ride_path_t p;
    ride_path_start(&p, path_buf, 256, O, 90);
    ride_path_straight(&p, 800);
    ride_path_arc(&p, 200, 90);
    ride_path_straight(&p, 1500);
    return (route_t){ path_buf, p.n };
}

static route_t path_long(void)       /* 5.3 km: gentle bends both ways, the tunnel is 1400-4400 m */
{
    ride_path_t p;
    ride_path_start(&p, path_buf, 256, O, 90);
    ride_path_straight(&p, 1500);
    ride_path_arc(&p, 400, 30);
    ride_path_straight(&p, 900);
    ride_path_arc(&p, 300, -60);
    ride_path_straight(&p, 800);
    ride_path_arc(&p, 500, 40);
    ride_path_straight(&p, 1400);
    return (route_t){ path_buf, p.n };
}

/* The vector map's road geometry near a point: the ridden road and a cross street through it. */
static geo_pt_t cross[2];
static size_t roads_near(void *ctx, geo_pt_t near, float radius, route_t *out, size_t max)
{
    out[0] = ridden;
    cross[0] = geo_offset(path_buf[3], -300, 0);
    cross[1] = geo_offset(path_buf[3], 300, 0);
    out[1] = (route_t){ cross, 2 };
    return max >= 2 ? 2 : 1;
}

static ride_spec_t base_spec(void)
{
    /* the wheel is 0.4 % smaller than the default setting until GNSS calibrates it (every 1 km) */
    return (ride_spec_t){ .v = 8, .reacq_s = 2, .gyro_bias = 0.003f, .circ_m = 2.096, .wheel = true, .imu_hz = 10 };
}

static void ride_straight_tunnel(void)
{
    ride_spec_t s = base_spec();
    s.path = path_straight(4000);
    s.tunnel_from_m = 1000; s.tunnel_to_m = 2000; s.end_s = 330;
    ride_result_t r = ride("straight 1 km, wheel", &s, NULL, NULL);
    CHECK(r.dr_max < 10);
    CHECK(r.jump < 10);
    CHECK_EQ(r.end, FUS_GNSS);
}

static void ride_bend_tunnel(void)
{
    ride_spec_t s = base_spec();
    s.path = path_bend();
    s.tunnel_from_m = 600; s.tunnel_to_m = 1600; s.end_s = 280;
    ride_result_t r = ride("bend 1 km, wheel, gyro only", &s, NULL, NULL);
    CHECK(r.dr_max < 15);
    CHECK(r.jump < 15);
    CHECK_EQ(r.end, FUS_GNSS);
    r = ride("bend 1 km, wheel, map roads", &s, NULL, roads_near);
    CHECK(r.dr_max < 10);
    CHECK_EQ(r.end, FUS_GNSS);
}

static void ride_long_tunnel(void)
{
    ride_spec_t s = base_spec();
    s.path = path_long();
    route_t route = s.path;
    s.tunnel_from_m = 1400; s.tunnel_to_m = 4400; s.grade = 0.02; s.end_s = 620;
    ride_result_t r = ride("long 3 km +2%, wheel, route", &s, &route, NULL);
    CHECK(r.dr_max < 20);                        /* 1.4 km before it: the circumference is only partly learnt */
    CHECK(r.alt_err < 3);
    CHECK(!r.lost);
    CHECK_EQ(r.end, FUS_GNSS);
    r = ride("long 3 km +2%, wheel, map roads", &s, NULL, roads_near);
    CHECK(r.dr_max < 20);
    CHECK_EQ(r.end, FUS_GNSS);
    r = ride("long 3 km +2%, wheel, gyro only", &s, NULL, NULL);
    CHECK(r.dr_max < 60);
    CHECK_EQ(r.end, FUS_GNSS);
    s.wheel = false; s.power_wheel = true;
    r = ride("long 3 km +2%, power meter wheel", &s, &route, NULL);
    CHECK(r.dr_max < 20);
    s.power_wheel = false; s.cadence = true;
    r = ride("long 3 km +2%, cadence, route", &s, &route, NULL);
    CHECK(r.dr_max < 25);
    CHECK(!r.lost);
    CHECK_EQ(r.end, FUS_GNSS);
    r = ride("long 3 km +2%, cadence, map roads", &s, NULL, roads_near);
    CHECK(r.dr_max < 25);
    CHECK_EQ(r.end, FUS_GNSS);
}

static void ride_stop_in_tunnel(void)
{
    ride_spec_t s = base_spec();
    s.path = path_straight(4000);
    s.tunnel_from_m = 1000; s.tunnel_to_m = 2000; s.stop_at_m = 1500; s.stop_s = 90; s.end_s = 420;
    ride_result_t r = ride("stop 90 s inside, wheel", &s, NULL, NULL);
    CHECK(r.dr_max < 10);
    CHECK(!r.lost);
    s.wheel = false; s.cadence = true;
    r = ride("stop 90 s inside, cadence", &s, NULL, NULL);
    CHECK(r.dr_max < 40);                        /* braking is coasting to the model until the IMU sees the stop */
    CHECK(!r.lost);                              /* the standstill counts as a measurement */
    CHECK_EQ(r.end, FUS_GNSS);
}

static void ride_multipath_exit(void)
{
    ride_spec_t s = base_spec();
    s.path = path_straight(4000);
    s.tunnel_from_m = 1000; s.tunnel_to_m = 2000; s.multipath_s = 5; s.end_s = 330;
    ride_result_t r = ride("exit with 5 s multipath, wheel", &s, NULL, NULL);
    CHECK(r.jump < 10);                          /* the 60-150 m jumps never reach the published position */
    CHECK(r.rejoin_s >= 5 + 2);
    CHECK_EQ(r.end, FUS_GNSS);
}

static void ride_imu_only(void)
{
    ride_spec_t s = base_spec();
    s.path = path_straight(3000);
    s.wheel = false;
    s.tunnel_from_m = 1000; s.tunnel_to_m = 1300; s.end_s = 250;
    ride_result_t r = ride("short 300 m, IMU only", &s, NULL, NULL);
    CHECK(r.dr_max < 15);
    CHECK_EQ(r.end, FUS_GNSS);
    s.tunnel_to_m = 2000; s.end_s = 300;         /* 125 s: longer than reckoning on the held speed may run */
    r = ride("1 km, IMU only", &s, NULL, NULL);
    CHECK(r.lost);
    CHECK_EQ(r.end, FUS_GNSS);
}

/* R4: with the IMU broken, reckoning still runs on the wheel along the last course; only turns are lost (the
 * banner of FIRMWARE §13.2 says so). */
static void ride_without_imu(void)
{
    ride_spec_t s = base_spec();
    s.no_imu = true;
    s.path = path_straight(4000);
    s.tunnel_from_m = 1000; s.tunnel_to_m = 2000; s.end_s = 330;
    ride_result_t r = ride("straight 1 km, wheel, no IMU", &s, NULL, NULL);
    CHECK(r.dr_max < 10);
    CHECK(!r.lost);
    CHECK_EQ(r.end, FUS_GNSS);
}

/* Guard: steady epochs that keep disagreeing with DR mean the reckoning is wrong: DR jumps to GNSS. */
static void dr_jumps_when_gnss_steadily_disagrees(void)
{
    uint32_t t = to_dr();
    geo_pt_t far = geo_offset(O, 300, 0);
    /* the first epoch has no good one before it to agree with, then 8 steady ones */
    for (int i = 1; i < 9; i++) { good(t + 1000u * i, geo_offset(far, 0, 8.0 * i)); CHECK_EQ(f.state, FUS_DR); }
    good(t + 9000, geo_offset(far, 0, 72));
    CHECK_EQ(f.state, FUS_GNSS);                 /* never through REJOIN */
}

/* Guard: epochs jumping about (multipath) do not count toward REJOIN even when each looks good. */
static void jumpy_epochs_do_not_rejoin(void)
{
    uint32_t t = to_dr();
    for (int i = 1; i <= 6; i++) good(t + 1000u * i, geo_offset(O, i % 2 ? 40 : -40, 0));
    CHECK_EQ(f.state, FUS_DR);
}

/* F uses the same gate as entering REJOIN: an epoch the gate let in does not bounce the blend back to DR. */
static void rejoin_gate_same_as_entry(void)
{
    uint32_t t = to_dr();
    f.dr_err_m = 100;                            /* a long reckoning: GNSS 80 m away is within its error */
    geo_pt_t g = geo_offset(O, 80, 0);
    for (int i = 1; i <= 3; i++) good(t + 1000u * i, geo_offset(g, 0, 8.0 * i));
    CHECK_EQ(f.state, FUS_REJOIN);
    good(t + 4000, geo_offset(g, 0, 32));
    CHECK_EQ(f.state, FUS_REJOIN);
}

/* On the route, the route's direction holds a small gyro drift so the wrong-direction check (90 deg for 5 s)
 * does not take a long tunnel off the route. */
static void route_holds_heading_against_gyro_drift(void)
{
    geo_pt_t pts[2] = { O, geo_offset(O, 0, 20000) };
    route_t r = { pts, 2 };
    fusion_init(&f, NULL);
    fusion_set_route(&f, &r);
    for (uint32_t t = 1000; t <= 3000; t += 1000) good(t, geo_offset(O, 0, 8.0 * t / 1000));
    uint32_t t = 3000;
    bad(t + 1000); bad(t + 2000); bad(t + 3000);
    t += 3000;
    CHECK(f.on_route);
    fusion_on_wheel(&f, 0, 0);
    double revs = 0;
    for (int s = 0; s < 300; s++) {              /* 300 s with 1 deg/s of uncalibrated gyro bias */
        for (int k = 1; k <= 10; k++) {
            imu_sample_t im = { .t_ms = t + 100u * k, .ax = (k & 1) ? 1.0f : -1.0f, .az = 9.81f, .gz = 0.0175f };
            fusion_on_imu(&f, &im, 1);
        }
        t += 1000;
        bad(t);
        revs += 8 / 2.105;
        fusion_on_wheel(&f, (uint32_t)revs, (uint16_t)(uint32_t)(t * 1.024));
        fusion_tick(&f, t);
    }
    CHECK(f.on_route);
}

/* Coasting (cadence 0) on the flat: rolling resistance and drag slow 8 m/s to about 6 m/s in 10 s. */
static void coasting_slows_down(void)
{
    uint32_t t = to_dr();
    CHECK_NEAR(f.speed_mps, 8, 0.01);
    for (int i = 1; i <= 10; i++) {
        fusion_on_cadence(&f, t + 1000u * i, 0);
        fusion_tick(&f, t + 1000u * i);
    }
    CHECK_EQ(fusion_speed_source(&f), FUS_SPD_COAST);
    CHECK(f.speed_mps > 5.5f && f.speed_mps < 7.0f);
}

static void gyro_bias_learnt_standing_still(void)
{
    fusion_init(&f, NULL);
    for (uint32_t ms = 10; ms <= 30000; ms += 10) {
        imu_sample_t s = { .t_ms = ms, .az = 9.81f, .gz = 0.01f };
        fusion_on_imu(&f, &s, 1);
    }
    CHECK(f.still);
    CHECK_NEAR(f.gyro_bias, 0.01, 1e-3);
    float h = f.heading_deg;
    imu_sample_t s = { .t_ms = 30010, .az = 9.81f, .gz = 0.01f };
    fusion_on_imu(&f, &s, 1);
    CHECK_NEAR(f.heading_deg, h, 1e-3);          /* standing: the heading does not drift */
}

/* An IMU that went silent integrates no yaw: GNSS turns must not be learnt as gyro bias. */
static void silent_imu_learns_no_bias(void)
{
    fusion_init(&f, NULL);
    imu_sample_t s = { .t_ms = 500, .az = 9.81f };
    fusion_on_imu(&f, &s, 1);
    for (uint32_t i = 1; i <= 10; i++) {
        nmea_fix_t x = fix(1000 * i, O, 8, 10.0f * i, true);
        fusion_on_gnss(&f, &x);
    }
    CHECK_NEAR(f.gyro_bias, 0, 1e-6);
}

/* The wheel stops and its sensor goes quiet, no IMU: the position stays, not the speed from before the tunnel. */
static void stopped_wheel_without_imu_stays(void)
{
    uint32_t t = to_dr();
    uint32_t revs = 100;
    fusion_on_wheel(&f, revs, 0);
    for (int i = 1; i <= 5; i++) {
        t += 1000;
        revs += 4;
        fusion_on_wheel(&f, revs, (uint16_t)(1024 * i));
        fusion_tick(&f, t);
    }
    for (int i = 0; i < 3; i++) {                /* same count: stopped */
        t += 1000;
        fusion_on_wheel(&f, revs, 5 * 1024);
        fusion_tick(&f, t);
    }
    snap_pos_t a, b;
    fusion_get(&f, &a);
    for (int i = 0; i < 20; i++) { t += 1000; fusion_tick(&f, t); }
    fusion_get(&f, &b);
    CHECK(geo_dist_m((geo_pt_t){ a.lat, a.lon }, (geo_pt_t){ b.lat, b.lon }) < 0.1);
    CHECK_NEAR(b.speed_mps, 0, 1e-6);
}

static void speed_source_order(void)
{
    fusion_init(&f, NULL);
    CHECK_EQ(fusion_speed_source(&f), FUS_SPD_IMU);
    fusion_on_cadence(&f, 1000, 80);
    CHECK_EQ(fusion_speed_source(&f), FUS_SPD_IMU);     /* metres per crank revolution not learnt yet */
    f.gear_m = 6;
    CHECK_EQ(fusion_speed_source(&f), FUS_SPD_CADENCE);
    fusion_on_cadence(&f, 2000, 0);
    CHECK_EQ(fusion_speed_source(&f), FUS_SPD_COAST);
    fusion_on_wheel(&f, 10, 100);
    CHECK_EQ(fusion_speed_source(&f), FUS_SPD_WHEEL);
    fusion_tick(&f, 6000);
    CHECK_EQ(fusion_speed_source(&f), FUS_SPD_IMU);     /* wheel and cadence both silent for 3 s */
}

static void heading_freezes_when_slow(void)
{
    fusion_init(&f, NULL);
    for (uint32_t t = 1000; t <= 3000; t += 1000) { nmea_fix_t x = fix(t, O, 5, 45, true); fusion_on_gnss(&f, &x); }
    nmea_fix_t x = fix(4000, O, 1.0f, 200, true);
    fusion_on_gnss(&f, &x);
    snap_pos_t s;
    fusion_get(&f, &s);
    CHECK(!s.heading_valid);
    CHECK_NEAR(s.heading_deg, 45, 1e-3);
}

int main(void)
{
    RUN(no_fix_needs_n_good);
    RUN(phone_in_and_out);
    RUN(phone_to_gnss_direct);
    RUN(gnss_holds_then_dr);
    RUN(silence_counts_as_bad);
    RUN(gnss_good_stays_gnss);
    RUN(dr_rejoin_then_gnss);
    RUN(rejoin_bad_back_to_dr);
    RUN(rejoin_diverge_back_to_dr);
    RUN(dr_lost_then_gnss_direct);
    RUN(dr_with_route_has_no_limit);
    RUN(dr_on_loop_joins_at_progress);
    RUN(hint_follows_fix_behind_window);
    RUN(dr_off_route_has_limit);
    RUN(location_source_projection);
    RUN(route_change_in_dr_ends_route);
    RUN(wheel_count_restart_no_jump);
    RUN(dr_lost_phone_if_better);
    RUN(phone_ignored_in_dr_and_gnss);
    RUN(tunnel_straight);
    RUN(tunnel_with_bend_on_route);
    RUN(tunnel_with_bend_gyro_only);
    RUN(heading_freezes_when_slow);
    RUN(dr_jumps_when_gnss_steadily_disagrees);
    RUN(jumpy_epochs_do_not_rejoin);
    RUN(rejoin_gate_same_as_entry);
    RUN(route_holds_heading_against_gyro_drift);
    RUN(coasting_slows_down);
    RUN(gyro_bias_learnt_standing_still);
    RUN(speed_source_order);
    RUN(silent_imu_learns_no_bias);
    RUN(stopped_wheel_without_imu_stays);
    printf("tunnel replays (position error against the synthetic truth):\n");
    RUN(ride_straight_tunnel);
    RUN(ride_bend_tunnel);
    RUN(ride_long_tunnel);
    RUN(ride_stop_in_tunnel);
    RUN(ride_multipath_exit);
    RUN(ride_imu_only);
    RUN(ride_without_imu);
    return DONE();
}
