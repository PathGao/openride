#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sim.h"
#include "ui_internal.h"

#define DEG (3.14159265358979 / 180)
#define GRID_M 250.0

const ui_pt_t sim_origin = { 22.5400, 113.9500 };

static geo_pt_t at(double n, double e) { return geo_offset((geo_pt_t){ sim_origin.lat, sim_origin.lon }, n, e); }

/* All on the 250 m grid: north 1500, east 1000, north 750, east 1000, north 500. */
static geo_pt_t route[SIM_ROUTE_N];
static const char *const road_in[SIM_ROUTE_N] = { "科苑路", "高新南七道", "科技南十二路", "深南大道", "沙河西路", "" };   /* entered at each vertex */

const geo_pt_t *sim_route(void)
{
    static const double ne[SIM_ROUTE_N][2] = { { 0, 0 }, { 1500, 0 }, { 1500, 1000 }, { 2250, 1000 }, { 2250, 2000 }, { 2750, 2000 } };
    if (route[0].lat == 0)
        for (int i = 0; i < SIM_ROUTE_N; i++) route[i] = at(ne[i][0], ne[i][1]);
    return route;
}

void sim_set_route(ui_model_t *m)
{
    const geo_pt_t *r = sim_route();
    for (int i = 0; i < SIM_ROUTE_N; i++) m->route[i] = (ui_pt_t){ r[i].lat, r[i].lon };
    m->route_n = SIM_ROUTE_N;
}

int sim_route_segs(model_seg_t *seg, int max)
{
    /* 5.75 km: a 1 km climb at 4~8 %, a dip, a steeper 1.2 km climb, then down to the finish */
    static const int8_t g[] = { 0, 1, 2, 4, 6, 8, 7, 5, 2, 0, -3, -5, -2, 0, 1, 3, 6, 8, 9, 10, 8, 4, 1, 0, -2, -4, -1, 0, 0 };
    const geo_pt_t *r = sim_route();
    double total = 0;
    for (int i = 1; i < SIM_ROUTE_N; i++) total += geo_dist_m(r[i - 1], r[i]);
    int n = 0;
    for (double at = 0; at < total && n < max; at += MODEL_SEG_M, n++)
        seg[n] = (model_seg_t){ (float)fmin(MODEL_SEG_M, total - at), g[n < (int)sizeof g ? n : (int)sizeof g - 1] };
    return n;
}

const model_params_t sim_rider_light = { .coach = { COACH_PARAMS_VERSION, 0, 280, 20000, 280 }, .rider_kg = 60 };
const model_params_t sim_rider_heavy = { .coach = { COACH_PARAMS_VERSION, 0, 200, 16000, 200 }, .rider_kg = 95 };

void sim_plan(ui_model_t *m, const model_params_t *p, double done_m, double wbal_j)
{
    model_seg_t seg[UI_PLAN_N];
    model_plan_seg_t out[UI_PLAN_N];
    int n = sim_route_segs(seg, UI_PLAN_N), k = (int)(done_m / MODEL_SEG_M);
    if (k > n) k = n;
    double total = 0;
    for (int i = 0; i < n; i++) total += seg[i].len_m;
    model_plan(p, seg + k, n - k, wbal_j, out);
    for (int i = k; i < n; i++) { m->plan_level[i] = out[i - k].level; m->plan_low[i] = out[i - k].low; }
    m->plan_n = (uint8_t)n;
    m->plan_done = (float)(done_m / total);
}

bool sim_next_turn(double along, int *type, float *dist, const char **road)
{
    const geo_pt_t *r = sim_route();
    double acc = 0;
    for (int i = 1; i < SIM_ROUTE_N; i++) {
        acc += geo_dist_m(r[i - 1], r[i]);
        if (acc <= along) continue;
        *dist = (float)(acc - along);
        *road = road_in[i];
        if (i == SIM_ROUTE_N - 1) { *type = UI_TURN_ARRIVE; return true; }
        double e1 = r[i].lon - r[i - 1].lon, n1 = r[i].lat - r[i - 1].lat, e2 = r[i + 1].lon - r[i].lon, n2 = r[i + 1].lat - r[i].lat;
        *type = e1 * n2 - n1 * e2 > 0 ? UI_TURN_LEFT : UI_TURN_RIGHT;
        return true;
    }
    return false;
}

/* ---- the phone's raster frames ---- */
static uint16_t c565(uint32_t hex) { return (uint16_t)(((hex >> 19) & 31) << 11 | ((hex >> 10) & 63) << 5 | ((hex >> 3) & 31)); }

static bool in_rect(double e, double n, double e0, double n0, double e1, double n1) { return e >= e0 && e < e1 && n >= n0 && n < n1; }

/* Distance from v to the nearest grid line. */
static double to_grid(double v) { double r = fmod(fmod(v, GRID_M) + GRID_M, GRID_M); return r < GRID_M / 2 ? r : GRID_M - r; }

void sim_paint_frame(ui_map_frame_t *f, ui_pt_t c, float mpp)
{
    static uint16_t px[512 * 512];
    f->img = (hal_img_t){ px, 512, 512, 512 };
    f->center = c; f->m_per_px = mpp; f->bearing_deg = 0;
    double ce = (c.lon - sim_origin.lon) * DEG * 6371000.0 * cos(sim_origin.lat * DEG), cn = (c.lat - sim_origin.lat) * DEG * 6371000.0;
    uint16_t bg = c565(0xF3F0E6), park = c565(0xBDE3A8), water = c565(0x9CC8F0), bld = c565(0xE2DDD0), edge = c565(0x7A7A7A), road = 0xFFFF;
    for (int y = 0; y < 512; y++)
        for (int x = 0; x < 512; x++) {
            double e = ce + (x + 0.5 - 256) * mpp, n = cn + (256 - y - 0.5) * mpp;
            double de = to_grid(e) / mpp, dn = to_grid(n) / mpp, d = fmin(de, dn);   /* in pixels */
            uint16_t v = bg;
            double be = fmod(fmod(e, GRID_M) + GRID_M, GRID_M), bn = fmod(fmod(n, GRID_M) + GRID_M, GRID_M);
            if (in_rect(be, bn, 40, 40, 100, 110) || in_rect(be, bn, 140, 130, 205, 200)) v = bld;
            if (in_rect(e, n, 300, 1600, 700, 1950)) v = park;
            if (in_rect(e, n, -600, 200, -150, 700)) v = water;
            if (d < 7.5) v = d < 6 ? road : edge;
            px[y * 512 + x] = v;
        }
}

/* ---- screenshot fixtures (docs/design/mockups) ---- */
void sim_fixture(ui_model_t *m)
{
    memset(m, 0, sizeof *m);
    for (int i = 0; i < UI_F_COUNT; i++) m->val[i] = NAN;
    for (int i = 0; i < UI_MAX_PLUGIN; i++) m->plugin_val[i] = NAN;
    m->clock_min = 14 * 60 + 32;
    m->loc = UI_LOC_FIX;
    m->phone = UI_PHONE_CONNECTED;
    m->sens[UI_SENS_HR] = UI_SENS_CONNECTED;
    m->sens[UI_SENS_POWER] = UI_SENS_CONNECTED;
    m->sens[UI_SENS_SPEED] = UI_SENS_CONNECTED;
    m->sens[UI_SENS_CADENCE] = UI_SENS_DISCONNECTED;
    m->battery_pct = 72;
    memcpy(m->key5, ui_key5_default, sizeof m->key5);
    m->light_rule = CUE_RULE_POWER;                  /* the light edge shows the power zone */
    m->backlight = true;
    m->scheme = UI_SCHEME_AUTO;
    m->storage_free_gb = 6.8f;
    m->fw_version = "fw 0.1.0";
    m->paired_sensors = 2;
    m->boot_progress = 62;
    float *v = m->val;
    v[UI_F_SPEED] = 32.5f; v[UI_F_DISTANCE] = 48.27f; v[UI_F_TIMER_TIME] = 6128; v[UI_F_HR] = 152; v[UI_F_HR_ZONE] = 4;
    v[UI_F_CADENCE] = 88; v[UI_F_POWER_3S] = 245; v[UI_F_POWER] = 251; v[UI_F_POWER_ZONE] = 3; v[UI_F_GRADE] = 6.4f;
    v[UI_F_ASCENT] = 812; v[UI_F_DIST_TO_DEST] = 12.6f; v[UI_F_CLOCK] = m->clock_min; v[UI_F_ELAPSED_TIME] = 6900;
    v[UI_F_ALTITUDE] = 236; v[UI_F_TEMPERATURE] = 21; v[UI_F_AVG_HR] = 138; v[UI_F_AVG_POWER] = 204; v[UI_F_AVG_SPEED] = 28.3f;
    m->stale_mask[UI_F_LR_BALANCE / 32] |= 1u << (UI_F_LR_BALANCE % 32);        /* power meter side lost */
    /* layout: page 2 of mockup 03, with a plugin cell, read through the real parser */
    int line;
    ui_layout_parse("{\"version\":1,\"pages\":[\n"
                    " {\"cells\":4,\"fields\":[\"speed\",\"distance\",\"timer_time\",\"hr\"]},\n"
                    " {\"cells\":8,\"fields\":[\"speed\",\"cadence\",\"power_3s\",\"hr\",\"grade\",\"ascent\",\"plugin:tpms/rear\",\"lr_balance\"]},\n"
                    " {\"cells\":6,\"fields\":[\"clock\",\"elapsed_time\",\"altitude\",\"temperature\",\"avg_hr\",\"avg_power\"]}]}",
                    &m->layout, &line);
    strcpy(m->plugin_label[0], "胎压后");
    strcpy(m->plugin_unit[0], "bar");
    m->plugin_val[0] = 4.1f; m->plugin_decimals[0] = 1;
    m->map_cells[0] = UI_F_SPEED; m->map_cells[1] = UI_F_DIST_TO_DEST;
    m->map_m_per_px = 4;
    m->heading_up = true;
    m->nav = UI_NAV_NONE;
    m->turn_dist_m = NAN;
    sim_set_route(m);
    m->pos = (ui_pt_t){ route[0].lat, route[0].lon };
    m->map_src = UI_MAP_AMAP_SDK;
    /* climb 2/5 of mockup 10: 13 points, 4.8 km, 6.1 % */
    static const float y[] = { 166, 162.6f, 158.35f, 152.4f, 145.6f, 137.1f, 132, 127.75f, 120.1f, 109.05f, 99.7f, 93.75f, 90.35f };
    m->profile_n = 13;
    for (int i = 0; i < 13; i++) m->profile[i] = 400 + (166 - y[i]) / (166 - 90.35f) * 293;
    m->climb_idx = 2; m->climb_count = 5; m->climb_len_m = 4800; m->climb_avg_grade = 6.1f; m->climb_done_m = 1630;
    v[UI_F_CLIMB_DIST_LEFT] = 3.1f; v[UI_F_CLIMB_ASCENT_LEFT] = 214; v[UI_F_CLIMB_GRADE_LEFT] = 6.9f;
    /* laps of mockup 11 */
    static const ui_lap_t laps[] = { { 581, 4870, 196 }, { 262, 2290, 249 }, { 248, 2310, 274 }, { 259, 2300, 255 }, { 245, 2300, 281 } };
    memcpy(m->laps, laps, sizeof laps);
    m->n_laps = 5;
    /* side bar: a plan of the route from the start for a 70 kg rider with CP 250, and time in heart-rate zones */
    model_params_t rider = { .coach = { COACH_PARAMS_VERSION, 0, 250, 20000, 250 }, .rider_kg = 70 };
    sim_plan(m, &rider, 0, 20000);
    static const uint32_t zs[8] = { 0, 900, 2100, 1800, 1000, 300 };
    memcpy(m->zone_s, zs, sizeof zs);
    m->zone_hr = true;
    v[UI_F_LAP_TIME] = 252; v[UI_F_LAP_DISTANCE] = 2.31f; v[UI_F_LAP_AVG_POWER] = 268;
    m->remaining_min = 70; m->backlight_gain_min = 40;
}

/* ---- synthetic replay (RECORDING.md v1) ---- */
static FILE *open_in(const char *dir, const char *name)
{
    char p[512];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    return fopen(p, "wb");
}

#define VARIA_SVC "6a4e3200-667b-11e3-949a-0800200c9a66"
#define VARIA_V1 "6a4e3203-667b-11e3-949a-0800200c9a66"

int sim_write_replay(const char *dir)
{
    /* the rider overshoots the turn onto 深南大道 by 150 m and comes back: off route for about 40 s */
    const geo_pt_t *r = sim_route();
    geo_pt_t path[] = { r[0], r[1], r[2], r[3], at(2400, 1000), r[3], r[4], r[5] };
    route_t pr = { path, sizeof path / sizeof *path };
    double len = 0;
    for (size_t i = 1; i < pr.n; i++) len += geo_dist_m(path[i - 1], path[i]);
    const int64_t t0 = 1000000000000LL, start_utc = 1796020200000LL;   /* 2026-11-30 06:30 UTC = 14:30 Beijing time */
    FILE *meta = open_in(dir, "meta.json"), *loc = open_in(dir, "location.csv"), *ble = open_in(dir, "ble.csv"),
         *baro = open_in(dir, "baro.csv"), *evt = open_in(dir, "events.csv");
    if (!meta || !loc || !ble || !baro || !evt) return -1;
    fprintf(meta, "{\"format\":\"openride-recording\",\"version\":1,\"device\":\"openride-sim\",\"android\":0,"
                  "\"start_utc_ms\":%lld,\"start_elapsed_ns\":%lld,\"sensors\":[],"
                  "\"ble\":[{\"addr_hash\":\"sim-hr\",\"service\":\"180d\",\"char\":\"2a37\",\"name\":\"HR\"},"
                  "{\"addr_hash\":\"sim-pwr\",\"service\":\"1818\",\"char\":\"2a63\",\"name\":\"PWR\"},"
                  "{\"addr_hash\":\"sim-radar\",\"service\":\"" VARIA_SVC "\",\"char\":\"" VARIA_V1 "\",\"name\":\"RTL\"}],"
                  "\"mount\":\"handlebar\"}\n",
            (long long)start_utc, (long long)t0);
    fprintf(loc, "t_ns,lat,lon,alt_m,h_acc_m,v_acc_m,speed_mps,bearing_deg,bearing_valid\n");
    fprintf(ble, "t_ns,service,char,hex\n");
    fprintf(baro, "t_ns,hpa\n");
    fprintf(evt, "t_ns,event\n%lld,start\n", (long long)(t0 + 2000000000LL));
    double s = 0, v = 0, crank = 0;
    for (int t = 0; s < len; t++) {
        int64_t tn = t0 + (int64_t)t * 1000000000LL;
        v = fmin(v + 1.0, 7.0 + 1.5 * sin(t / 37.0));                        /* accelerate, then cruise around 25 km/h */
        double bearing;
        geo_pt_t p = geo_along(&pr, s, &bearing);
        double alt = 20 + 60 * (1 - cos(fmin(s / len, 1) * 3.14159));           /* one long climb */
        fprintf(loc, "%lld,%.7f,%.7f,%.1f,4.0,6.0,%.2f,%.1f,%s\n", (long long)tn, p.lat, p.lon, alt, v, bearing, v > 1.5 ? "true" : "false");
        fprintf(baro, "%lld,%.2f\n", (long long)tn + 500000000LL, 1013.25 * pow(1 - alt / 44330.0, 5.255));
        int hr = (int)(105 + 50 * (1 - exp(-t / 120.0)) + 4 * sin(t / 9.0)), pw = (int)(190 + 70 * sin(t / 23.0));
        fprintf(ble, "%lld,180d,2a37,00%02x\n", (long long)tn + 200000000LL, hr);
        /* cadence from the gear: the rider keeps about 90 rpm, except 120-170 s stuck in 50x17 (too hard) and 260-300 s
         * in 50x25 (spinning), where the ride model should advise a shift */
        static const int cogs[] = { 28, 25, 23, 21, 19, 17, 15, 14, 13, 12, 11 };
        int cog = 21;
        for (int i = 0; i < 11; i++) if (fabs(v * 60 / (2.105 * 50.0 / cogs[i]) - 90) < fabs(v * 60 / (2.105 * 50.0 / cog) - 90)) cog = cogs[i];
        if (t >= 120 && t < 170) cog = 17;
        if (t >= 260 && t < 300) cog = 25;
        double rpm = v < 1.5 ? 0 : v * 60 / (2.105 * 50.0 / cog);
        crank += rpm / 60;
        double since = rpm > 0 ? (crank - floor(crank)) / (rpm / 60) : 0;          /* last whole revolution, s ago */
        unsigned revs = (unsigned)crank & 0xFFFF, evt_t = (unsigned)((t + 0.3 - since) * 1024) & 0xFFFF;
        fprintf(ble, "%lld,1818,2a63,2000%02x%02x%02x%02x%02x%02x\n", (long long)tn + 300000000LL, pw & 0xFF, pw >> 8,
                revs & 0xFF, revs >> 8, evt_t & 0xFF, evt_t >> 8);
        /* rear radar, 4 frames a second: a car closing at 6 m/s from 60 s, a fast one at 12 m/s from 104 s, two together
         * from 200 s. A sequence byte alone when the road behind is empty. */
        static const struct { int t0; double u; } cars[] = { { 60, 6 }, { 104, 12 }, { 200, 5 }, { 206, 9 } };
        for (int q = 0; q < 4; q++) {
            double tq = t + q * 0.25;
            char hex[64];
            int n = snprintf(hex, sizeof hex, "%02x", (t * 4 + q) & 0xFF);
            for (int c = 0; c < 4; c++) {
                double range = 150 - cars[c].u * (tq - cars[c].t0);
                if (tq >= cars[c].t0 && range > 3) n += snprintf(hex + n, sizeof hex - n, "%02x%02x00", 0x80 | (c + 1), (int)range);
            }
            fprintf(ble, "%lld," VARIA_SVC "," VARIA_V1 ",%s\n", (long long)(tn + 350000000LL + q * 250000000LL), hex);
        }
        s += v;
    }
    fclose(meta); fclose(loc); fclose(ble); fclose(baro); fclose(evt);
    return 0;
}

bool sim_load_full_font(const char *dir, int w)
{
    static const char *const parts[][4] = { { "16" }, { "21a", "21b" }, { "32a", "32b", "32c", "32d" } };
    const void *bin[4];
    uint32_t size[4];
    int px = ui_full_font_px(w);
    int n = 0, set = px == 32 ? 2 : px == 21 ? 1 : 0;
    for (; n < 4 && parts[set][n]; n++) {
        char path[512];
        snprintf(path, sizeof path, "%s/ui_font_cn%s.bin", dir, parts[set][n]);
        FILE *f = fopen(path, "rb");
        if (!f) { fprintf(stderr, "missing %s (run firmware/tools/gen_fonts.py)\n", path); return false; }
        fseek(f, 0, SEEK_END);
        long k = ftell(f);
        rewind(f);
        void *b = malloc((size_t)k);
        size_t got = fread(b, 1, (size_t)k, f);
        fclose(f);
        if (got != (size_t)k) return false;
        bin[n] = b;
        size[n] = (uint32_t)k;
    }
    return ui_fonts_init(bin, size, n);
}
