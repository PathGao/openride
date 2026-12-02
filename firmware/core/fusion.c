#include "fusion.h"
#include <math.h>
#include <string.h>
#include "proto/openride/link/live.pb.h"

#define PI 3.14159265358979323846
#define WHEEL_FRESH_MS 3000u
#define WHEEL_STOP_MS  2000u
#define WHEEL_MAX_MPS  40.0f      /* more since the last notification is a counter reset, not riding */
#define CAD_FRESH_MS   3000u
#define CAD_PEDAL_RPM  30.0f      /* less is coasting */
#define G              9.81f
#define CRR            0.005f     /* coasting model: rolling resistance, road tyre on asphalt */
#define DRAG_K         0.0025f    /* 0.5 x air density 1.2 x CdA 0.35 m^2 / 85 kg rider and bike, per metre */
#define STILL_DEV      0.08f      /* m/s^2: mean |a| deviation below this is no vibration */
#define STILL_YAW      0.05f      /* rad/s */
#define STILL_MS       1000u
#define IMU_FRESH_MS   500u

void fusion_default_params(fusion_params_t *p)
{
    *p = (fusion_params_t){
        .hdop_max = 2.5f, .sats_min = 6, .cn0_min = 25.0f, .good_n = 3,
        .bad_to_dr_ms = 2000, .epoch_ms = 1000, .epoch_gap_ms = 1500,
        .dr_max_m = 5000.0f, .dr_nowheel_max_ms = 60000,
        .rejoin_ms = 3000, .rejoin_diverge_m = 50.0f,
        .heading_min_mps = 1.5f, .wheel_circ_m = 2.105f, .wheel_autocal = true,
        .phone_stale_ms = 5000, .route_snap_m = 30.0f, .road_snap_m = 20.0f, .disagree_n = 8,
    };
}

void fusion_init(fusion_t *f, const fusion_params_t *p)
{
    memset(f, 0, sizeof *f);
    if (p) f->prm = *p;
    else fusion_default_params(&f->prm);
    f->state = FUS_NO_FIX;
    f->route_hint_m = -1;
}

static float wrap360(float d) { d = fmodf(d, 360.0f); return d < 0 ? d + 360.0f : d; }
static float wrap180(float d) { d = wrap360(d); return d > 180.0f ? d - 360.0f : d; }

static bool wheel_fresh(const fusion_t *f) { return f->wheel_seen && f->now_ms - f->wheel_ms <= WHEEL_FRESH_MS; }
static bool cad_fresh(const fusion_t *f) { return f->cad_seen && f->now_ms - f->cad_ms <= CAD_FRESH_MS; }
/* signed: an epoch's time can trail the last IMU sample */
static bool imu_fresh(const fusion_t *f) { return f->imu_last_ms && (int32_t)(f->now_ms - f->imu_last_ms) <= (int32_t)IMU_FRESH_MS; }
static bool gnss_now(const fusion_t *f) { return f->state == FUS_GNSS && !f->bad_timing; }

fusion_speed_t fusion_speed_source(const fusion_t *f)
{
    if (wheel_fresh(f)) return FUS_SPD_WHEEL;
    if (!cad_fresh(f)) return FUS_SPD_IMU;
    if (f->cad_rpm < CAD_PEDAL_RPM) return FUS_SPD_COAST;
    return f->gear_m > 0 ? FUS_SPD_CADENCE : FUS_SPD_IMU;
}

/* Grade from the barometer over the ridden distance, for the coasting model. */
static void grade_track(fusion_t *f, double step)
{
    if (!f->baro_ok) return;
    f->grade_d += step;
    if (f->grade_d < 20.0) return;
    float g = (float)((f->baro_alt - f->grade_alt) / f->grade_d);
    f->grade = g > 0.2f ? 0.2f : g < -0.2f ? -0.2f : g;
    f->grade_alt = f->baro_alt;
    f->grade_d = 0;
}

/* Move the published position. Distance counts only while moving and not on a jump from nothing. */
static void move_to(fusion_t *f, geo_pt_t p, bool count)
{
    if (count && f->speed_mps >= 0.5f) {
        double d = geo_dist_m(f->pos, p);
        f->dist_m += d;
        grade_track(f, d);
    }
    f->pos = p;
}

static void refresh(fusion_t *f)
{
    f->heading_valid = f->state != FUS_NO_FIX && f->speed_mps >= f->prm.heading_min_mps;
    if (f->heading_valid) f->heading_pub = f->heading_deg;
}

static bool gnss_good(const fusion_t *f, const nmea_fix_t *x)
{
    return x->valid && x->hdop <= f->prm.hdop_max && x->sats >= f->prm.sats_min && x->cn0_avg >= f->prm.cn0_min;
}

static void gnss_update(fusion_t *f, const nmea_fix_t *x, bool count)
{
    geo_pt_t g = { x->lat, x->lon };
    f->speed_mps = x->speed_mps;
    move_to(f, g, count);
    f->alt_m = x->alt_m;
    f->alt_valid = x->alt_valid;
    f->hacc_m = x->hdop * 3.0f;
    bool fast = x->speed_mps >= f->prm.heading_min_mps;

    /* gyro bias about the vertical: compare yaw integrated since the last epoch with the GNSS course change.
     * A slow average (about 30 epochs): the course is noisy and the bias drifts slowly. */
    const nmea_fix_t *l = &f->last_fix;
    uint32_t dt = x->mono_ms - l->mono_ms;
    bool span = f->have_last_fix && dt > 0 && dt <= 2000;
    if (span && imu_fresh(f)) {             /* a silent IMU integrates nothing: no bias to learn */
        bool last_fast = l->speed_mps >= f->prm.heading_min_mps;
        float expect = NAN;
        if (fast && last_fast) expect = (float)(-wrap180(x->course_deg - l->course_deg) * PI / 180.0);
        else if (x->speed_mps < 0.3f && l->speed_mps < 0.3f) expect = 0;
        if (!isnan(expect)) {
            if (f->bias_n < 33) f->bias_n++;        /* a plain mean at first, then 1/33 per epoch */
            f->gyro_bias += (f->gyro_acc - expect) / (dt / 1000.0f) / f->bias_n;
        }
    }
    f->wheel_since_fix_m = 0;
    if (fast) f->heading_deg = x->course_deg;
}

/* Circumference from GNSS: wheel revolutions against the Doppler speed over the same notification intervals.
 * Not fix-to-fix steps (position noise lengthens each step: +1 % at 8 m/s with 1.5 m of noise), and not
 * separate per-epoch sums (they run a second ahead of the revolutions at the window's edges). */
static void wheel_autocal(fusion_t *f, uint32_t revs, uint32_t dt_ms)
{
    if (!f->prm.wheel_autocal || !gnss_now(f) || f->speed_mps <= 3.0f || dt_ms > WHEEL_FRESH_MS) return;
    f->cal_revs += revs;
    f->cal_gnss_m += f->speed_mps * dt_ms / 1000.0;
    if (f->cal_gnss_m < 1000.0) return;               /* 1 km: whole revolutions quantise to 0.2 % */
    double est = f->cal_gnss_m / f->cal_revs, c = f->prm.wheel_circ_m;
    if (fabs(est - c) < 0.1 * c) f->prm.wheel_circ_m = (float)(0.8 * c + 0.2 * est);
    f->cal_gnss_m = f->cal_revs = 0;
}

static void dr_advance(fusion_t *f, double d);

/* First bad epoch in GNSS: start reckoning from the last good fix, replaying the wheel travel since.
 * The state stays GNSS until C, but the position keeps moving instead of freezing for 2 s. */
static void dr_begin(fusion_t *f)
{
    f->dr_pos = f->pos;
    f->dr_dist_m = 0;
    f->dr_start_ms = f->now_ms;
    f->dr_last_ms = f->have_last_fix ? f->last_fix.mono_ms : f->now_ms;
    f->dr_err_m = f->hacc_m;
    f->meas_ms = f->now_ms;
    f->v_hold = f->speed_mps;
    f->disagree_count = 0;
    f->on_route = f->on_road = false;
    geo_match_t m;
    if (f->route && geo_match_near(f->route, f->pos, f->route_hint_m, &m) == 0 && m.off_m <= f->prm.route_snap_m) {
        f->on_route = true;
        f->route_along_m = m.along_m;
        f->route_wrong_dir_ms = 0;
    }
    double replay = f->wheel_since_fix_m;
    f->wheel_since_fix_m = 0;
    if (replay > 0) { dr_advance(f, replay); f->dr_last_ms = f->now_ms; }
}

static bool dr_active(const fusion_t *f)
{
    return f->state == FUS_DR || f->state == FUS_REJOIN || f->state == FUS_DR_LOST || (f->state == FUS_GNSS && f->bad_timing);
}

static void check_limit(fusion_t *f)   /* event D */
{
    if (f->state != FUS_DR || f->on_route) return;
    bool far = f->dr_dist_m > f->prm.dr_max_m;
    bool blind = f->now_ms - f->meas_ms > f->prm.dr_nowheel_max_ms;
    if (far || blind) f->state = FUS_DR_LOST;
}

/* Pull a small gyro heading error toward the matched road; a real turn (over 30 deg) is left alone. */
static void heading_nudge(fusion_t *f, double road_brg)
{
    float e = wrap180((float)road_brg - f->heading_deg);
    if (fabsf(e) < 30.0f) f->heading_deg = wrap360(f->heading_deg + 0.2f * e);
}

/* Map matching without a route: snap onto the nearest road within road_snap_m that runs along the heading
 * (either direction). false when the map has nothing that fits. */
static bool road_snap(fusion_t *f, geo_pt_t *p)
{
    if (!f->roads) return false;
    route_t r[FUSION_ROADS_MAX];
    size_t n = f->roads(f->roads_ctx, *p, f->prm.road_snap_m, r, FUSION_ROADS_MAX);
    geo_match_t best = { .off_m = INFINITY };
    size_t bi = 0;
    for (size_t i = 0; i < n && i < FUSION_ROADS_MAX; i++) {
        geo_match_t m;
        if (geo_match(&r[i], *p, &m) || m.off_m > f->prm.road_snap_m || m.off_m >= best.off_m) continue;
        float a = fabsf(wrap180(f->heading_deg - (float)m.bearing_deg));
        if (a > 90.0f) a = 180.0f - a;
        if (a > 30.0f) continue;
        best = m;
        bi = i;
    }
    if (isinf(best.off_m)) return false;
    *p = geo_along(&r[bi], best.along_m, NULL);
    double brg = best.bearing_deg;
    if (fabsf(wrap180(f->heading_deg - (float)brg)) > 90.0f) brg += 180.0;
    heading_nudge(f, brg);
    return true;
}

/* Error growth per metre: along the track by speed source, across it by how the position is held. */
static float err_rate(const fusion_t *f)
{
    static const float along[] = { [FUS_SPD_WHEEL] = 0.01f, [FUS_SPD_CADENCE] = 0.05f, [FUS_SPD_COAST] = 0.10f,
                                   [FUS_SPD_IMU] = 0.15f };
    return along[fusion_speed_source(f)] + (f->on_route ? 0.0f : f->on_road ? 0.01f : 0.02f);
}

static void dr_advance(fusion_t *f, double d)
{
    if (d <= 0) return;
    geo_pt_t p;
    if (f->on_route) {
        double brg;
        f->route_along_m += d;
        f->route_hint_m = f->route_along_m;
        p = geo_along(f->route, f->route_along_m, &brg);
        /* leave the route when the gyro heading disagrees with it for 5 s */
        if (fabsf(wrap180(f->heading_deg - (float)brg)) > 90.0f) {
            if (!f->route_wrong_dir_ms) f->route_wrong_dir_ms = f->now_ms ? f->now_ms : 1;
            else if (f->now_ms - f->route_wrong_dir_ms >= 5000) f->on_route = false;
        } else {
            f->route_wrong_dir_ms = 0;
            heading_nudge(f, brg);
        }
    } else {
        double h = f->heading_deg * PI / 180.0;
        p = geo_offset(f->dr_pos, d * cos(h), d * sin(h));
        f->on_road = road_snap(f, &p);
    }
    f->dr_pos = p;
    f->dr_dist_m += d;
    f->dr_err_m += (float)d * err_rate(f);
    if (f->state != FUS_REJOIN) {        /* REJOIN blends dr_pos into the next GNSS epoch instead */
        move_to(f, p, true);
        f->hacc_m = f->dr_err_m;
    }
    check_limit(f);
}

/* The epoch moved from the previous good one about as far as the speed says. */
static bool steady_epoch(const fusion_t *f, const nmea_fix_t *x)
{
    const nmea_fix_t *l = &f->last_fix;
    uint32_t dt = x->mono_ms - l->mono_ms;
    if (!f->have_last_fix || !dt || dt > 2000) return false;
    double moved = geo_dist_m((geo_pt_t){ l->lat, l->lon }, (geo_pt_t){ x->lat, x->lon });
    double expect = 0.5 * (l->speed_mps + x->speed_mps) * dt / 1000.0;
    return fabs(moved - expect) <= 10.0 + 0.3 * expect;
}

static void ev_good(fusion_t *f, const nmea_fix_t *x)   /* A, plus E and F during REJOIN */
{
    f->bad_timing = false;
    if (f->good_count < 255) f->good_count++;
    bool enough = f->good_count >= f->prm.good_n;
    switch (f->state) {
    case FUS_NO_FIX: case FUS_PHONE: case FUS_DR_LOST:
        if (enough) { gnss_update(f, x, false); f->state = FUS_GNSS; }   /* jump, no REJOIN */
        break;
    case FUS_GNSS:
        gnss_update(f, x, true);
        break;
    case FUS_DR: {
        /* Count toward REJOIN only epochs that moved like the speed says since the last one (a multipath jump
         * does not) and lie within the reckoning's error bound plus F's margin. Steady epochs that keep
         * disagreeing mean the reckoning is wrong: jump, as from DR_LOST. */
        geo_pt_t g = { x->lat, x->lon };
        double off = geo_dist_m(f->dr_pos, g);
        bool steady = steady_epoch(f, x);
        if (off > f->prm.rejoin_diverge_m + f->dr_err_m) {
            f->good_count = 0;
            f->disagree_count = steady ? f->disagree_count + 1 : 0;
            if (f->disagree_count >= f->prm.disagree_n) { gnss_update(f, x, false); f->state = FUS_GNSS; }
            break;
        }
        f->disagree_count = 0;
        if (!steady) f->good_count = 1;
        if (f->good_count >= f->prm.good_n) {
            f->state = FUS_REJOIN;
            f->rejoin_start_ms = f->now_ms;
            uint32_t len = (uint32_t)(off / 5.0 * 1000.0);     /* slide at most 5 m/s faster than riding */
            f->rejoin_len_ms = len > f->prm.rejoin_ms ? len : f->prm.rejoin_ms;
        }
        break;
    }
    case FUS_REJOIN: {
        geo_pt_t g = { x->lat, x->lon };
        if (geo_dist_m(f->dr_pos, g) > f->prm.rejoin_diverge_m + f->dr_err_m) {   /* F: the same gate as entering */
            f->state = FUS_DR;
            f->good_count = 0;
            break;
        }
        float k = (float)(f->now_ms - f->rejoin_start_ms) / (float)f->rejoin_len_ms;
        if (k >= 1.0f) { gnss_update(f, x, true); f->state = FUS_GNSS; break; }   /* E */
        geo_pt_t p = { f->dr_pos.lat + k * (g.lat - f->dr_pos.lat), f->dr_pos.lon + k * (g.lon - f->dr_pos.lon) };
        f->speed_mps = x->speed_mps;
        move_to(f, p, true);
        f->hacc_m = (1 - k) * f->dr_err_m + k * x->hdop * 3.0f;
        break;
    }
    }
}

/* B, and C once it has lasted since `since`: the bad epoch itself, or for a missing epoch the time it was due. */
static void ev_bad(fusion_t *f, uint32_t since)
{
    f->good_count = 0;
    bool first = !f->bad_timing;
    if (first) { f->bad_timing = true; f->bad_since_ms = since; }
    if (f->state == FUS_REJOIN) {
        f->state = FUS_DR;
        f->dr_pos = f->pos;        /* go on from the blended position */
    } else if (f->state == FUS_GNSS) {
        if (first) dr_begin(f);
        if (f->now_ms - f->bad_since_ms >= f->prm.bad_to_dr_ms) f->state = FUS_DR;
    }
}

void fusion_on_gnss(fusion_t *f, const nmea_fix_t *x)
{
    f->now_ms = x->mono_ms;
    f->last_epoch_ms = x->mono_ms;
    if (x->utc_ms) { f->utc_base_ms = x->utc_ms; f->mono_base_ms = x->mono_ms; }
    bool good = gnss_good(f, x);
    if (good) ev_good(f, x);
    else ev_bad(f, f->now_ms);
    f->last_fix = *x;
    f->have_last_fix = good;
    f->gyro_acc = 0;                 /* yaw since this epoch, whatever the state */
    refresh(f);
    /* Off the route near the hint (reckoning overshot, a detour rejoined behind it): a fix on the route anywhere
     * moves the hint. */
    geo_match_t m;
    if (!f->route || !gnss_now(f)) return;
    if (geo_match_near(f->route, f->pos, f->route_hint_m, &m) == 0 && m.off_m > f->prm.route_snap_m)
        geo_match(f->route, f->pos, &m);
    if (m.off_m <= f->prm.route_snap_m) f->route_hint_m = m.along_m;
}

/* A speed source says the bike moves: then a quiet IMU is a smooth road, not a standstill. */
static bool moving(const fusion_t *f)
{
    if (wheel_fresh(f)) return f->wheel_speed > 0.5f;
    if (cad_fresh(f) && f->cad_rpm >= CAD_PEDAL_RPM) return true;
    return gnss_now(f) && f->speed_mps > 0.5f;
}

void fusion_on_imu(fusion_t *f, const imu_sample_t *s, size_t n)
{
    for (size_t i = 0; i < n; i++, s++) {
        float norm = sqrtf(s->ax * s->ax + s->ay * s->ay + s->az * s->az);
        if (norm > 1.0f) {
            float a[3] = { s->ax / norm, s->ay / norm, s->az / norm };
            float w = f->up_init ? 0.02f : 1.0f;
            for (int k = 0; k < 3; k++) f->up[k] += w * (a[k] - f->up[k]);
            float un = sqrtf(f->up[0] * f->up[0] + f->up[1] * f->up[1] + f->up[2] * f->up[2]);
            for (int k = 0; k < 3; k++) f->up[k] /= un;
            f->up_init = true;
        }
        f->acc_mean += 0.1f * (norm - f->acc_mean);
        f->acc_dev += 0.1f * (fabsf(norm - f->acc_mean) - f->acc_dev);
        if (f->imu_last_ms && s->t_ms > f->imu_last_ms && s->t_ms - f->imu_last_ms < 500 && f->up_init) {
            float dt = (s->t_ms - f->imu_last_ms) / 1000.0f;
            float raw = s->gx * f->up[0] + s->gy * f->up[1] + s->gz * f->up[2];   /* ccw about the vertical */
            bool quiet = f->acc_dev < STILL_DEV && fabsf(raw) < STILL_YAW;
            if (!quiet) f->quiet_since = 0;
            else if (!f->quiet_since) f->quiet_since = s->t_ms ? s->t_ms : 1;
            bool was = f->still;
            f->still = f->quiet_since && s->t_ms - f->quiet_since >= STILL_MS && !moving(f);
            if (f->still && !was && f->speed_mps > 0.5f) f->v_hold = f->speed_mps;
            if (f->still) {
                f->gyro_bias += 0.02f * (raw - f->gyro_bias);   /* standing: all of it is bias */
            } else {
                float yaw = raw - f->gyro_bias;
                f->heading_deg = wrap360(f->heading_deg - (float)(yaw * dt * 180.0 / PI));
                f->gyro_acc += yaw * dt;
            }
        }
        f->imu_last_ms = s->t_ms;
        if ((int32_t)(s->t_ms - f->now_ms) > 0) f->now_ms = s->t_ms;
    }
    refresh(f);
}

void fusion_on_wheel(fusion_t *f, uint32_t cum_revs, uint16_t evt)
{
    /* first notification, reconnect, or a sensor whose count restarted (it rebooted): no delta */
    bool reset = (cum_revs - f->wheel_revs) * f->prm.wheel_circ_m > WHEEL_MAX_MPS * ((f->now_ms - f->wheel_ms) / 1000.0f + 1);
    if (!f->wheel_seen || !wheel_fresh(f) || reset) {
        f->wheel_seen = true;
        f->wheel_revs = cum_revs;
        f->wheel_evt = evt;
        f->wheel_ms = f->wheel_rev_ms = f->now_ms;
        return;
    }
    uint32_t revs = cum_revs - f->wheel_revs;
    uint16_t dt = (uint16_t)(evt - f->wheel_evt);
    uint32_t since = f->now_ms - f->wheel_ms;
    f->wheel_ms = f->now_ms;
    if (revs && dt) {
        f->wheel_speed = (float)(revs * f->prm.wheel_circ_m / (dt / 1024.0));
        f->wheel_rev_ms = f->now_ms;
    } else if (f->now_ms - f->wheel_rev_ms >= WHEEL_STOP_MS) {
        f->wheel_speed = 0;
    }
    f->wheel_revs = cum_revs;
    f->wheel_evt = evt;
    double d = revs * (double)f->prm.wheel_circ_m;
    if (dr_active(f)) {
        f->speed_mps = f->wheel_speed;
        f->dr_last_ms = f->meas_ms = f->now_ms;
        dr_advance(f, d);
    } else if (f->state == FUS_GNSS) {
        f->wheel_since_fix_m += d;
        wheel_autocal(f, revs, since);
    }
    refresh(f);
}

void fusion_on_phone(fusion_t *f, const phone_loc_t *loc)
{
    if (!loc) {                                      /* H */
        f->phone_valid = false;
        if (f->state == FUS_PHONE) f->state = FUS_NO_FIX;
        refresh(f);
        return;
    }
    f->phone = *loc;
    f->phone_valid = true;
    if ((int32_t)(loc->mono_ms - f->now_ms) > 0) f->now_ms = loc->mono_ms;
    geo_pt_t p = { loc->lat, loc->lon };
    bool take = f->state == FUS_NO_FIX || f->state == FUS_PHONE ||
                (f->state == FUS_DR_LOST && loc->hacc_m < f->dr_err_m);   /* G */
    if (take) {
        move_to(f, p, f->state == FUS_PHONE);
        f->hacc_m = loc->hacc_m;
        if (f->state != FUS_PHONE) { f->speed_mps = 0; f->alt_valid = false; }
        if (loc->utc_ms && !f->utc_base_ms) { f->utc_base_ms = loc->utc_ms; f->mono_base_ms = loc->mono_ms; }
        f->state = FUS_PHONE;
    }
    refresh(f);
}

void fusion_set_route(fusion_t *f, const route_t *r)
{
    f->route = r && r->n >= 2 ? r : NULL;
    f->on_route = false;
    f->route_hint_m = -1;
}

/* Speed without a wheel: cadence x metres per crank revolution; coasting slows by rolling resistance, drag and
 * the barometer's grade; IMU only holds the speed from before. A standstill seen by the IMU stops all three. */
static float dr_speed(fusion_t *f, float dt)
{
    float v = f->speed_mps;
    if (imu_fresh(f) && f->still) { f->meas_ms = f->now_ms; return 0; }
    switch (fusion_speed_source(f)) {
    case FUS_SPD_CADENCE:
        f->meas_ms = f->now_ms;
        return f->cad_rpm / 60.0f * f->gear_m;
    case FUS_SPD_COAST:
        for (float t = 0; t < dt; t += 0.1f) {
            float h = dt - t < 0.1f ? dt - t : 0.1f;
            v -= (G * (CRR + f->grade) + DRAG_K * v * v) * h;
            if (v < 0) v = 0;
        }
        return v;
    default:   /* moving again after an IMU standstill: the speed from before it; no IMU: a stopped wheel stays 0 */
        return v > 0.1f || !imu_fresh(f) ? v : f->v_hold;
    }
}

void fusion_tick(fusion_t *f, uint32_t now)
{
    f->now_ms = now;
    if (now - f->last_epoch_ms > f->prm.epoch_gap_ms) ev_bad(f, f->last_epoch_ms + f->prm.epoch_ms);
    if (f->phone_valid && now - f->phone.mono_ms >= f->prm.phone_stale_ms) fusion_on_phone(f, NULL);
    if (f->wheel_seen && now - f->wheel_rev_ms >= WHEEL_STOP_MS) f->wheel_speed = 0;
    if (dr_active(f)) {
        if (!wheel_fresh(f)) {
            float dt = (now - f->dr_last_ms) / 1000.0f;
            f->speed_mps = dr_speed(f, dt);
            dr_advance(f, f->speed_mps * dt);
        } else {
            f->speed_mps = f->wheel_speed;
        }
        f->dr_last_ms = now;
        check_limit(f);
    }
    refresh(f);
}

void fusion_on_cadence(fusion_t *f, uint32_t now, float rpm)
{
    if ((int32_t)(now - f->now_ms) > 0) f->now_ms = now;
    f->cad_rpm = rpm;
    f->cad_ms = now;
    f->cad_seen = true;
    /* metres per crank revolution (gear ratio x circumference), learnt while pedalling at a known speed */
    float ref = wheel_fresh(f) ? f->wheel_speed : gnss_now(f) ? f->speed_mps : NAN;
    if (rpm >= CAD_PEDAL_RPM && ref > 2.0f) {
        float m = ref / (rpm / 60.0f);
        f->gear_m = f->gear_m > 0 ? f->gear_m + 0.5f * (m - f->gear_m) : m;
    }
}

float fusion_baro_alt_m(float hpa) { return 44330.0f * (1.0f - powf(hpa / 1013.25f, 0.1903f)); }

void fusion_on_baro(fusion_t *f, uint32_t now, float hpa)
{
    if ((int32_t)(now - f->now_ms) > 0) f->now_ms = now;
    float a = fusion_baro_alt_m(hpa);
    if (!f->baro_ok) f->grade_alt = a;
    f->baro_alt = a;
    f->baro_ok = true;
    if (gnss_now(f) && f->alt_valid) {
        float off = f->alt_m - a;
        f->baro_off = f->baro_off_ok ? f->baro_off + 0.05f * (off - f->baro_off) : off;
        f->baro_off_ok = true;
    } else if (dr_active(f) && f->baro_off_ok) {
        f->alt_m = a + f->baro_off;          /* altitude in the tunnel from pressure, on the GNSS datum */
        f->alt_valid = true;
    }
}

void fusion_set_roads(fusion_t *f, fusion_roads_fn fn, void *ctx)
{
    f->roads = fn;
    f->roads_ctx = ctx;
    if (!fn) f->on_road = false;
}

fusion_state_t fusion_get(const fusion_t *f, snap_pos_t *o)
{
    memset(o, 0, sizeof *o);
    o->state = f->state;
    o->utc_ms = f->utc_base_ms ? f->utc_base_ms + (int32_t)(f->now_ms - f->mono_base_ms) : 0;
    o->dist_m = (uint32_t)f->dist_m;
    if (f->state == FUS_NO_FIX) return f->state;
    o->lat = f->pos.lat;
    o->lon = f->pos.lon;
    o->alt_m = f->alt_m;
    o->alt_valid = f->alt_valid;
    o->speed_mps = f->speed_mps;
    o->hacc_m = f->hacc_m;
    o->heading_valid = f->heading_valid;
    o->heading_deg = f->heading_valid ? f->heading_deg : f->heading_pub;
    return f->state;
}

int fusion_location_source(fusion_state_t s)
{
    switch (s) {
    case FUS_PHONE:   return openride_link_LocationSource_LOCATION_PHONE;
    case FUS_GNSS:    return openride_link_LocationSource_LOCATION_GNSS;
    case FUS_DR:
    case FUS_DR_LOST: return openride_link_LocationSource_LOCATION_DEAD_RECKONING;   /* DR_LOST: hacc is the error bound */
    case FUS_REJOIN:  return openride_link_LocationSource_LOCATION_FUSED;
    default:          return openride_link_LocationSource_LOCATION_SOURCE_UNSPECIFIED;
    }
}

bool fusion_gnss_fix(fusion_state_t s) { return s == FUS_GNSS || s == FUS_REJOIN; }
