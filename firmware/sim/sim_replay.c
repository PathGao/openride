/* RECORDING.md replay into core: location, IMU, baro and BLE rows go to fusion and the sensors merge through
 * core/replay (the same feed the host tests use), the ride model gives shift advice, baro rows the altitude.
 * Fusion follows the simulated route, as nav hands it the route on the device. The simulator also stands in
 * for the phone (navigation status and raster frames from the synthetic world) and for the rec service's ride
 * numbers. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fusion.h"
#include "model.h"
#include "nav.h"
#include "recording.h"
#include "replay.h"
#include "sensors.h"
#include "sim.h"
#include "ui_internal.h"

static const char *const files[RCD_KINDS] = { "location.csv", "nmea.txt", "imu.csv", "baro.csv", "ble.csv", "events.csv" };

typedef struct { char *p; } cursor_t;

struct sim_replay {
    rcd_meta_t meta;
    char *buf[RCD_KINDS];
    cursor_t cur[RCD_KINDS];
    rcd_source_t src[RCD_KINDS];
    int n_src;
    rcd_event_t ev;
    bool has_ev;
    int64_t sec;                       /* last whole second handled */
    fusion_t fus;
    replay_t feed;
    nav_t nav;
    route_t route;
    double route_prog;                 /* last matched progress, -1 before the first */
    uint32_t off_since, reroute_since;
    int phone_status;
    /* sensors */
    sensors_t sens;
    uint8_t heard;                     /* SNAP_HAS_* seen at least once */
    model_t model;
    int plan_seg;                      /* segment of the last replan, -1 = none */
    uint32_t plan_ms;
    float alt;
    /* ride */
    rec_state_t last_rec;
    double dist0, dist, lap_dist0, lap_power_sum, power_sum, hr_sum, last_alt, grade_alt, grade_dist;
    uint32_t timer, lap_t0, n_power, n_hr, lap_n_power;
    float pw[30];
    float max_speed, max_hr, max_power, ascent, descent;
    bool prompted;
    ui_map_frame_t frame;
    bool have_frame;
};

static const char *next_line(void *ctx)
{
    cursor_t *c = ctx;
    if (!c->p || !*c->p) return NULL;
    char *l = c->p, *e = strchr(l, '\n');
    if (e) { *e = 0; c->p = e + 1; } else c->p = l + strlen(l);
    return l;
}

static char *slurp(const char *dir, const char *name)
{
    char p[512];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *b = malloc(n + 1);
    b[fread(b, 1, n, f)] = 0;
    fclose(f);
    return b;
}

sim_replay_t *sim_replay_open(const char *dir)
{
    sim_replay_t *r = calloc(1, sizeof *r);
    char *meta = slurp(dir, "meta.json");
    if (!meta || rcd_parse_meta(meta, &r->meta) != 0) { fprintf(stderr, "%s: no openride-recording v1 meta.json\n", dir); free(meta); free(r); return NULL; }
    free(meta);
    for (int k = 0; k < RCD_KINDS; k++) {
        if (!(r->buf[k] = slurp(dir, files[k]))) continue;
        r->cur[k].p = r->buf[k];
        r->src[r->n_src++] = (rcd_source_t){ .kind = (rcd_kind_t)k, .next_line = next_line, .ctx = &r->cur[k] };
    }
    r->has_ev = rcd_next(r->src, r->n_src, &r->ev);
    fusion_params_t p;
    fusion_default_params(&p);
    fusion_init(&r->fus, &p);
    nav_init(&r->nav);
    r->route = (route_t){ sim_route(), SIM_ROUTE_N };
    r->route_prog = -1;
    nav_actions_t a;
    nav_event_t e = { .kind = NAV_EV_ROUTE_PART0, .route_id = 1 };
    nav_step(&r->nav, &e, &a);
    r->phone_status = 1;                                             /* NAV_ACTIVE */
    r->sec = -1;
    r->alt = NAN;
    sensors_init(&r->sens);
    replay_init(&r->feed, &r->meta, &r->fus, &r->sens);
    fusion_set_route(&r->fus, &r->route);
    /* the simulated rider: CP = FTP 250 W, W' 20 kJ, 2 x 11 road bike */
    model_params_t mp = { .coach = { COACH_PARAMS_VERSION, 0, 250, 20000, 250 }, .chainrings = { 34, 50 }, .n_front = 2,
                          .cogs = { 28, 25, 23, 21, 19, 17, 15, 14, 13, 12, 11 }, .n_rear = 11, .wheel_m = SENS_WHEEL_M, .habit_rpm = 90 };
    model_init(&r->model, &mp);
    r->plan_seg = -1;
    return r;
}

static void feed(sim_replay_t *r, const rcd_event_t *ev, rec_t *rec)
{
    if (ev->kind == RCD_BARO) r->alt = fusion_baro_alt_m(ev->u.baro.hpa);
    if (replay_feed(&r->feed, ev)) return;
    if (ev->kind == RCD_EVENT && strcmp(ev->u.text, "start") == 0 && rec->state == REC_IDLE) {
        rec_actions_t a;
        rec_step(rec, REC_EV_K4_SHORT, &a);
    }
}

static void reset_ride(sim_replay_t *r, ui_model_t *m)
{
    r->dist0 = r->fus.dist_m; r->dist = 0; r->timer = 0; r->lap_t0 = 0; r->lap_dist0 = 0;
    r->power_sum = r->hr_sum = r->lap_power_sum = 0; r->n_power = r->n_hr = r->lap_n_power = 0;
    r->max_speed = r->max_hr = r->max_power = r->ascent = r->descent = 0;
    r->last_alt = r->grade_alt = r->alt; r->grade_dist = 0;
    memset(r->pw, 0, sizeof r->pw);
    m->n_laps = 0;
    memset(m->zone_s, 0, sizeof m->zone_s);
}

static void lap(sim_replay_t *r, ui_model_t *m, ui_t *u, uint32_t now)
{
    if (m->n_laps == UI_MAX_LAPS) memmove(m->laps, m->laps + 1, (UI_MAX_LAPS - 1) * sizeof *m->laps), m->n_laps--;
    m->laps[m->n_laps++] = (ui_lap_t){ r->timer - r->lap_t0, (float)(r->dist - r->lap_dist0),
                                       r->lap_n_power ? (float)(r->lap_power_sum / r->lap_n_power) : NAN };
    r->lap_t0 = r->timer; r->lap_dist0 = r->dist; r->lap_power_sum = 0; r->lap_n_power = 0;
    char b[32];
    snprintf(b, sizeof b, TX(LAP_BANNER), m->n_laps + 1);
    ui_banner(u, SIM_ID_LAP, b, now);
}

void sim_replay_actions(sim_replay_t *r, const rec_actions_t *a, ui_model_t *m, ui_t *u, uint32_t now)
{
    if (a->lap) lap(r, m, u, now);
}

static float avg_last(const float *pw, uint32_t timer, int n)
{
    float s = 0;
    int k = (int)fmin(n, timer);
    for (int i = 0; i < k; i++) s += pw[(timer - 1 - i) % 30];
    return k ? s / k : NAN;
}

static void second(sim_replay_t *r, int64_t sec, ui_model_t *m, rec_t *rec, ui_t *u, uint32_t now)
{
    uint32_t ms = (uint32_t)(sec * 1000);
    fusion_tick(&r->fus, ms);
    snap_pos_t p;
    fusion_state_t fs = fusion_get(&r->fus, &p);
    m->loc = fs == FUS_NO_FIX ? UI_LOC_SEARCH : fs == FUS_PHONE ? UI_LOC_PHONE : fs == FUS_DR || fs == FUS_DR_LOST ? UI_LOC_DR : UI_LOC_FIX;
    m->dr_lost = fs == FUS_DR_LOST;
    int64_t utc = rcd_utc_ms(&r->meta, r->meta.start_elapsed_ns + sec * 1000000000LL);
    m->clock_min = (int32_t)((utc / 60000 + 8 * 60) % (24 * 60));    /* the phone's TimeSync gives Beijing time */
    float *v = m->val;
    v[UI_F_CLOCK] = (float)m->clock_min;
    snap_sensor_t sn;
    radar_snap_t rv;
    sensors_get(&r->sens, ms, &sn, &rv);
    r->heard |= sn.present;
    bool hr_ok = sn.present & SNAP_HAS_HR, pw_ok = sn.present & SNAP_HAS_POWER, cad_ok = sn.present & SNAP_HAS_CADENCE;
    float hr = sn.hr_bpm, power = sn.power_w;
    /* nothing heard yet: searching; heard, then 5 s of silence: disconnected */
    m->sens[UI_SENS_HR] = hr_ok ? UI_SENS_CONNECTED : r->heard & SNAP_HAS_HR ? UI_SENS_DISCONNECTED : UI_SENS_SEARCHING;
    m->sens[UI_SENS_POWER] = pw_ok ? UI_SENS_CONNECTED : r->heard & SNAP_HAS_POWER ? UI_SENS_DISCONNECTED : UI_SENS_SEARCHING;
    v[UI_F_HR] = hr_ok ? hr : NAN;
    v[UI_F_POWER] = pw_ok ? power : NAN;
    v[UI_F_CADENCE] = cad_ok ? sn.cadence_rpm : NAN;
    v[UI_F_HR_ZONE] = hr_ok ? (hr < 114 ? 1 : hr < 133 ? 2 : hr < 152 ? 3 : hr < 171 ? 4 : 5) : NAN;
    v[UI_F_POWER_ZONE] = pw_ok ? (power < 138 ? 1 : power < 188 ? 2 : power < 225 ? 3 : power < 263 ? 4 : 5) : NAN;
    v[UI_F_ALTITUDE] = r->alt;
    m->radar_on = rv.connected;
    m->radar = rv.threat;
    m->radar_n = rv.n;
    for (int i = 0; i < rv.n; i++) m->radar_cars[i] = (ui_radar_car_t){ rv.car[i].threat, rv.car[i].side, rv.car[i].range_dm / 10.0f };
    if (fs == FUS_NO_FIX) { v[UI_F_SPEED] = NAN; m->shift = 0; ui_refresh(u); return; }
    model_in_t mi = { .has_power = pw_ok, .has_cadence = cad_ok, .has_speed = true, .power_w = power, .cadence_rpm = sn.cadence_rpm,
                      .speed_mps = p.speed_mps, .grade_pct = v[UI_F_GRADE], .grade_ahead_pct = NAN };
    model_out_t mo;
    model_step(&r->model, &mi, &mo);
    m->shift = mo.dir;
    m->pos = (ui_pt_t){ p.lat, p.lon };
    m->heading_deg = p.heading_deg;
    v[UI_F_SPEED] = p.speed_mps * 3.6f;
    v[UI_F_HEADING] = p.heading_deg;
    v[UI_F_GPS_ACCURACY] = p.hacc_m;
    /* ride numbers (the device's rec service will own these) */
    if (rec->state == REC_ACTIVE && r->last_rec == REC_IDLE) reset_ride(r, m);
    r->last_rec = rec->state;
    if (rec->state == REC_ACTIVE) {
        r->dist = r->fus.dist_m - r->dist0;
        r->timer++;
        r->max_speed = fmaxf(r->max_speed, v[UI_F_SPEED]);
        if (pw_ok) { r->pw[(r->timer - 1) % 30] = power; r->power_sum += power; r->n_power++; r->lap_power_sum += power; r->lap_n_power++;
                     r->max_power = fmaxf(r->max_power, power); }
        if (hr_ok) { r->hr_sum += hr; r->n_hr++; r->max_hr = fmaxf(r->max_hr, hr); }
        if (!isnan(r->alt)) {
            if (isnan(r->last_alt)) r->last_alt = r->grade_alt = r->alt;
            float d = r->alt - (float)r->last_alt;
            if (d >= 1) { r->ascent += d; r->last_alt = r->alt; } else if (d <= -1) { r->descent -= d; r->last_alt = r->alt; }
            if (r->dist - r->grade_dist >= 20) {
                v[UI_F_GRADE] = (float)((r->alt - r->grade_alt) / (r->dist - r->grade_dist) * 100);
                r->grade_alt = r->alt; r->grade_dist = r->dist;
            }
        }
        if (r->dist - r->lap_dist0 >= 1000) lap(r, m, u, now);              /* auto lap every 1 km in the simulator */
    }
    v[UI_F_DISTANCE] = (float)(r->dist / 1000);
    v[UI_F_TIMER_TIME] = (float)r->timer;
    v[UI_F_ELAPSED_TIME] = (float)r->timer;
    v[UI_F_AVG_SPEED] = r->timer ? (float)(r->dist / r->timer * 3.6) : NAN;
    v[UI_F_MAX_SPEED] = r->max_speed;
    v[UI_F_AVG_HR] = r->n_hr ? (float)(r->hr_sum / r->n_hr) : NAN;
    v[UI_F_MAX_HR] = r->n_hr ? r->max_hr : NAN;
    v[UI_F_AVG_POWER] = r->n_power ? (float)(r->power_sum / r->n_power) : NAN;
    v[UI_F_MAX_POWER] = r->n_power ? r->max_power : NAN;
    v[UI_F_POWER_3S] = r->n_power ? avg_last(r->pw, r->timer, 3) : NAN;
    v[UI_F_POWER_10S] = r->n_power ? avg_last(r->pw, r->timer, 10) : NAN;
    v[UI_F_POWER_30S] = r->n_power ? avg_last(r->pw, r->timer, 30) : NAN;
    v[UI_F_ASCENT] = r->ascent;
    v[UI_F_DESCENT] = r->descent;
    v[UI_F_WORK] = (float)(r->power_sum / 1000);
    v[UI_F_LAP_COUNT] = m->n_laps + 1;
    v[UI_F_LAP_TIME] = (float)(r->timer - r->lap_t0);
    v[UI_F_LAP_DISTANCE] = (float)((r->dist - r->lap_dist0) / 1000);
    v[UI_F_LAP_AVG_POWER] = r->lap_n_power ? (float)(r->lap_power_sum / r->lap_n_power) : NAN;
    if (m->n_laps) { v[UI_F_LAST_LAP_TIME] = (float)m->laps[m->n_laps - 1].time_s; v[UI_F_LAST_LAP_AVG_POWER] = m->laps[m->n_laps - 1].avg_power_w; }
    if (rec->state == REC_IDLE && v[UI_F_SPEED] > 8 && !r->prompted) { r->prompted = true; ui_banner(u, SIM_ID_START, TX(START_PROMPT), now); }
    /* the phone: NavState from its own matching (30 m for 5 s, ANDROID §8.3), reroute after 3 s */
    geo_match_t gm;
    geo_match_near(&r->route, (geo_pt_t){ p.lat, p.lon }, r->route_prog, &gm);
    r->route_prog = gm.along_m;
    if (r->phone_status == 1 && gm.off_m > 30) { if (!r->off_since) r->off_since = ms; if (ms - r->off_since >= 5000) { r->phone_status = 2; r->reroute_since = ms; } }
    else if (r->phone_status == 1) r->off_since = 0;
    if (r->phone_status == 2 && ms - r->reroute_since >= 3000) r->phone_status = 3;
    if ((r->phone_status == 2 || r->phone_status == 3) && gm.off_m < 20) { r->phone_status = 1; r->off_since = 0; }
    if (gm.total_m - gm.along_m < 30 && gm.off_m < 30) r->phone_status = 5;
    nav_actions_t na;
    nav_event_t ne = { .kind = NAV_EV_NAV_STATE, .status = r->phone_status, .route_id = 1, .now_ms = ms };
    nav_step(&r->nav, &ne, &na);
    m->nav = r->nav.state == NAV_FOLLOW_PHONE ? (ui_nav_t)r->nav.phone_status : r->nav.state == NAV_SELF ? UI_NAV_SELF
           : r->nav.state == NAV_SELF_OFF ? UI_NAV_SELF_OFF : r->nav.state == NAV_SELF_ARRIVED ? UI_NAV_ARRIVED : UI_NAV_NONE;
    const char *road = "";
    if (!sim_next_turn(gm.along_m, &m->turn_type, &m->turn_dist_m, &road)) m->turn_dist_m = NAN;
    snprintf(m->next_road, sizeof m->next_road, "%s", road);
    v[UI_F_DIST_TO_TURN] = m->turn_dist_m;
    v[UI_F_DIST_TO_DEST] = (float)((gm.total_m - gm.along_m) / 1000);
    v[UI_F_OFF_ROUTE_DIST] = (float)gm.off_m;
    /* side bar: replan the rest of the route from the W'bal we have now, on each new segment or every 30 s; the
     * ridden part only moves between replans */
    int seg = (int)(gm.along_m / MODEL_SEG_M);
    if (seg != r->plan_seg || ms - r->plan_ms >= 30000) {
        sim_plan(m, &r->model.p, gm.along_m, r->model.wbal_on ? r->model.wbal.bal_j : 0);
        r->plan_seg = seg; r->plan_ms = ms;
    } else m->plan_done = (float)(gm.along_m / gm.total_m);
    if (rec->state == REC_ACTIVE && hr_ok) { m->zone_s[(int)v[UI_F_HR_ZONE]]++; m->zone_hr = true; }
    /* the phone's raster frame: a new one when we get within 300 m of its edge */
    if (!r->have_frame || geo_dist_m((geo_pt_t){ r->frame.center.lat, r->frame.center.lon }, (geo_pt_t){ p.lat, p.lon }) > 700) {
        sim_paint_frame(&r->frame, m->pos, 4);
        r->have_frame = true;
    }
    m->frame = &r->frame;
    m->map_src = UI_MAP_AMAP_SDK;
    ui_refresh(u);
}

bool sim_replay_run(sim_replay_t *r, double t_s, ui_model_t *m, rec_t *rec, ui_t *u, uint32_t now)
{
    int64_t target = r->meta.start_elapsed_ns + (int64_t)(t_s * 1e9);
    while (r->has_ev && r->ev.t_ns <= target) {
        int64_t s = (r->ev.t_ns - r->meta.start_elapsed_ns) / 1000000000LL;
        while (r->sec < s - 1) second(r, ++r->sec, m, rec, u, now);
        feed(r, &r->ev, rec);
        r->has_ev = rcd_next(r->src, r->n_src, &r->ev);
    }
    int64_t s = (target - r->meta.start_elapsed_ns) / 1000000000LL;
    while (r->sec < s && r->has_ev) second(r, ++r->sec, m, rec, u, now);
    return r->has_ev;
}
