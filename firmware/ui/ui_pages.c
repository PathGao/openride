/* Ring pages: data cells (ui.md §6), map (§7), climb (§9), laps (§10). */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ui_internal.h"
#include "model.h"

#define DEG (3.14159265358979 / 180)
#define MAP_Y 24
#define POS_X 120
#define POS_Y (UI_H - 95)  /* own position on screen (ui.md §7): 31 units above the bottom row */
#define MAP_BOTTOM (UI_H - 64)

/* ---- data cells ---- */
static int num_for(int n, int row)
{
    switch (n) {
    case 1: return NUM80; case 2: return NUM72; case 3: return NUM56; case 4: return NUM52;
    case 5: return row == 0 ? NUM56 : NUM40; case 6: return NUM44; case 8: return NUM40; default: return NUM30;
    }
}

/* Sensor whose loss blanks the field (ui.md §6.3). Averages and maxima keep their value; cadence can come
 * from the power meter, so it follows neither sensor. */
static int field_sensor(int f)
{
    switch (f) {
    case UI_F_HR: case UI_F_HR_ZONE: return UI_SENS_HR;
    case UI_F_POWER: case UI_F_POWER_3S: case UI_F_POWER_10S: case UI_F_POWER_30S: case UI_F_POWER_ZONE:
    case UI_F_POWER_PER_KG: case UI_F_LR_BALANCE: return UI_SENS_POWER;
    default: return -1;
    }
}

/* "--" with the orange label: a paired source that stopped (sensor not connected, plugin past ttl_s). */
static bool stale(const ui_model_t *m, int f)
{
    if (f >= UI_F_PLUGIN0) return m->plugin_stale >> (f - UI_F_PLUGIN0) & 1;
    int k = field_sensor(f);
    if (k >= 0 && m->sens[k] != UI_SENS_CONNECTED && m->sens[k] != UI_SENS_UNPAIRED) return true;
    return m->stale_mask[f / 32] >> (f % 32) & 1;
}

/* "--" with the normal label: nothing to measure (ui.md §6.3 rows 2, 5, 6). */
static bool no_value(const ui_model_t *m, int f)
{
    if (f >= UI_F_PLUGIN0) return false;
    int k = field_sensor(f);
    if (k >= 0 && m->sens[k] == UI_SENS_UNPAIRED) return true;
    switch (f) {
    case UI_F_DIST_TO_DEST: case UI_F_DIST_TO_TURN: case UI_F_ETA:
        return m->nav == UI_NAV_NONE || m->nav == UI_NAV_PAUSED;
    case UI_F_OFF_ROUTE_DIST:
        return !ui_off_route(m);
    case UI_F_CLIMB_DIST_LEFT: case UI_F_CLIMB_ASCENT_LEFT: case UI_F_CLIMB_GRADE_LEFT: return m->climb_count == 0;
    case UI_F_HEADING: case UI_F_GPS_ACCURACY: return m->loc == UI_LOC_SEARCH;
    default: return false;
    }
}

/* Grade bands as state levels: <3 % green, 3~6 yellow, 6~9 red, 9~12 magenta, >=12 purple. No orange: that is the
 * route's (visual.md). */
static int grade_level(float g) { return model_grade_level(g); }

/* State level of a cell (index into ui_zone_rgb), 0 = none. Nothing beside "--": a lost sensor has no state. */
static int cell_level(const ui_model_t *m, int f, float v)
{
    if (isnan(v)) return 0;
    float z;
    switch (f) {
    case UI_F_HR: z = m->val[UI_F_HR_ZONE]; break;
    case UI_F_POWER: case UI_F_POWER_3S: case UI_F_POWER_10S: case UI_F_POWER_30S: z = m->val[UI_F_POWER_ZONE]; break;
    case UI_F_HR_ZONE: case UI_F_POWER_ZONE: z = v; break;
    case UI_F_GRADE: case UI_F_CLIMB_GRADE_LEFT: return grade_level(v);
    default: return 0;
    }
    return isnan(z) || z < 1 || z > 7 ? 0 : (int)z;
}

/* The zone number beside the name, so the state never rests on colour (ui.md §13.2). Day: ink chip on the coloured
 * cell; night: the zone colour with black text on the dark block. */
static void zone_chip(ui_t *u, lv_obj_t *s, int x, int y, int z, bool night)
{
    char b[4];
    snprintf(b, sizeof b, "Z%d", z);
    lv_color_t bg = night ? lv_color_hex(ui_zone_rgb[z]) : P(u, C_FG), fg = night ? lv_color_black() : P(u, C_BG);
    lv_obj_set_style_radius(ui_box(s, x, y, 22, 16, bg), ui_px(2), 0);
    ui_txt(s, ui_f.lat13, fg, x + 11, y + 13, AL_C, 22, b);
}

/* Height of the digits above the baseline, in units. */
static int digit_h(const lv_font_t *f)
{
    lv_font_glyph_dsc_t g;
    if (!lv_font_get_glyph_dsc(f, &g, '8', 0)) return f->line_height - f->base_line;
    return (int)ceilf((g.box_h + g.ofs_y) / ui_geo.k);
}

static void draw_cell(ui_t *u, lv_obj_t *s, int x, int y, int w, int h, int f, int num, bool tight)
{
    ui_model_t *m = u->m;
    bool plug = f >= UI_F_PLUGIN0, night = ui_is_night(u);
    int slot = f - UI_F_PLUGIN0;
    const char *name = plug ? m->plugin_label[slot] : ui_fields[f].name;
    const char *unit = plug ? m->plugin_unit[slot] : ui_fields[f].unit;
    float v = plug ? m->plugin_val[slot] : m->val[f];
    bool st = stale(m, f);
    char b[24];
    if (st || no_value(m, f)) v = NAN;
    if (plug) snprintf(b, sizeof b, isnan(v) ? "--" : "%.*f", m->plugin_decimals[slot], v);
    else ui_field_format(f, v, b, sizeof b, &unit);
    int lvl = cell_level(m, f, v);
    lv_color_t muted = P(u, C_FG2);
    if (night) {                                        /* B: a rounded block, the state as a bar along its foot and in its digits */
        int in = tight ? 1 : 2;                         /* under a band the blocks sit closer */
        x += 2; y += in; w -= 4; h -= 2 * in;
        lv_obj_t *c = ui_box(s, x, y, w, h, P(u, C_CARD));
        lv_obj_set_style_radius(c, ui_px(6), 0);
        if (lvl) {
            lv_obj_set_style_border_side(c, LV_BORDER_SIDE_BOTTOM, 0);
            lv_obj_set_style_border_width(c, ui_px(4), 0);
            lv_obj_set_style_border_color(c, lv_color_hex(ui_zone_rgb[lvl]), 0);
        }
    } else if (lvl) {                                   /* C: the whole cell in the state colour, all text ink */
        ui_box(s, x, y, w, h, lv_color_hex(ui_zone_rgb[lvl]));
        muted = P(u, C_FG);
    }
    /* label baseline and the room under the number; tight: a band above the page made the cell shorter (ui.md §11): first
     * the label line and the foot give up their spare units, then, only if the digits still meet the label, the
     * number goes down one size at a time */
    int lab = 18, foot = h >= 70 ? 8 : 6;
    if (tight) {
        if (h - foot - digit_h(ui_num[num]) < lab + 6) { lab = 15; foot = night ? 5 : 3; }   /* night: clear of the state bar */
        while (num > 0 && h - foot - digit_h(ui_num[num]) < lab + 6) num--;
    }
    lv_color_t label = st ? P(u, C_WARN_TXT) : muted;
    int uw = ui_text_w(ui_f.cn16, unit), right = x + w - (plug ? 18 : 6);
    int nw = ui_text_w(ui_f.cn16, name), room = right - (uw ? uw + 4 : 0) - (x + 6);
    ui_txt(s, ui_f.cn16, label, x + 6, y + lab, AL_L, nw > room ? room : 0, name);
    if (unit[0]) ui_txt(s, ui_f.cn16, muted, right, y + lab, AL_R, 0, unit);
    if (plug) ui_tri(s, x + w - 15, y + 2, x + w - 3, y + 2, x + w - 3, y + 14, P(u, C_LINK));
    bool chip = f == UI_F_HR || f == UI_F_POWER || f == UI_F_POWER_3S || f == UI_F_POWER_10S || f == UI_F_POWER_30S;
    if (chip && lvl) zone_chip(u, s, x + 6 + nw + 6, y + lab - 13, lvl, night);
    while (num > 0 && ui_text_w(ui_num[num], b) > w - 8) num--;   /* too wide: one size down, never cut */
    lv_color_t numc = night && lvl ? lv_color_hex(ui_zone_rgb[lvl]) : P(u, C_NUM);
    ui_txt(s, ui_num[num], numc, x + w / 2, y + h - foot, AL_C, w, b);
}

/* Day hairline between cells; at night the gaps between the blocks do it. */
static void cell_sep(ui_t *u, lv_obj_t *s, int x, int y, int w, int h)
{
    if (!ui_is_night(u)) ui_box(s, x, y, w, h, P(u, C_LINE));
}

/* ui.md §6.1: rows of one or two cells, 2 px lines between, leftover pixels to the last row. */
void ui_draw_cells(ui_t *u, lv_obj_t *s, int x, int y, int w, int h, const uint8_t *fields, int n)
{
    int rows = n <= 4 ? n : n == 5 ? 3 : n / 2;
    int rh = (h - 2 * (rows - 1)) / rows, extra = h - 2 * (rows - 1) - rh * rows, i = 0, cy = y;
    bool tight = y > 24;                                /* a band above (ui.md §11) */
    if (tight) { cy += extra; extra = 0; }              /* all rows alike, so all numbers one size */
    for (int r = 0; r < rows; r++) {
        int hh = rh + (r == rows - 1 ? extra : 0), num = num_for(n, r);
        if (n <= 4 || (n == 5 && r == 0)) draw_cell(u, s, x, cy, w, hh, fields[i++], num, tight);
        else {
            int cw = (w - 2) / 2;
            draw_cell(u, s, x, cy, cw, hh, fields[i++], num, tight);
            cell_sep(u, s, x + cw, cy, 1, hh);
            draw_cell(u, s, x + cw + 2, cy, w - cw - 2, hh, fields[i++], num, tight);
        }
        if (r < rows - 1) cell_sep(u, s, x, cy + hh, w, 1);
        cy += hh + 2;
    }
}

/* ---- map ---- */
static uint16_t rgb565(lv_color_t c) { return lv_color_to_u16(c); }

static void fill(hal_img_t *img, uint16_t c)
{
    for (int y = 0; y < img->h; y++) for (int x = 0; x < img->w; x++) img->px[y * img->stride + x] = c;
}

/* East/north metres of p from o (equirectangular, fine for a few km). */
static void en(ui_pt_t o, ui_pt_t p, double *e, double *n)
{
    *e = (p.lon - o.lon) * DEG * 6371000.0 * cos(o.lat * DEG);
    *n = (p.lat - o.lat) * DEG * 6371000.0;
}

/* Screen position of p in units: own position at (POS_X, POS_Y), `up` is the bearing that points up. mpp is metres
 * per pixel, so a unit is mpp * k metres. */
static lv_point_precise_t project(ui_pt_t pos, float up, float mpp, ui_pt_t p)
{
    double e, n, c = cos(up * DEG), s = sin(up * DEG), mpu = mpp * ui_geo.k;
    en(pos, p, &e, &n);
    return (lv_point_precise_t){ POS_X + (e * c - n * s) / mpu, POS_Y - (e * s + n * c) / mpu };
}

static void badge(ui_t *u, lv_obj_t *s, int y, const char *t, bool warn)
{
    const lv_font_t *f = t[0] == 'O' ? ui_f.lat13 : ui_f.cn14;
    int w = ui_text_w(f, t) + 12;
    ui_box(s, 228 - w, y, w, 20, warn ? P(u, C_WARN) : P(u, C_FG));
    ui_txt(s, f, warn ? lv_color_black() : P(u, C_BG), 228 - w / 2, y + 15, AL_C, w, t);
}

static void scale_bar(ui_t *u, lv_obj_t *s, float mpp)
{
    static const int steps[] = { 20, 50, 100, 200, 500, 1000, 2000, 5000 };
    int d = steps[0];
    float mpu = mpp * ui_geo.k;                         /* metres per unit */
    for (unsigned i = 0; i < sizeof steps / sizeof *steps && steps[i] / mpu <= 80; i++) d = steps[i];
    char b[16];
    if (d >= 1000) snprintf(b, sizeof b, "%d km", d / 1000); else snprintf(b, sizeof b, "%d m", d);
    ui_box(s, 8, MAP_BOTTOM - 20, (int)(d / mpu), 4, P(u, C_FG));
    ui_txt(s, ui_f.lat13, P(u, C_FG), 8, MAP_BOTTOM - 26, AL_L, 0, b);
}

static void own_arrow(ui_t *u, lv_obj_t *s, float rot)
{
    /* chevron: tip, right wing, notch, left wing (mockup 05), rotated by rot degrees about the position */
    static const float pts[2][4][2] = { { { 0, -19 }, { 14, 15 }, { 0, 7 }, { -14, 15 } }, { { 0, -24 }, { 17, 18 }, { 0, 11 }, { -17, 18 } } };
    float c = cosf(rot * (float)DEG), sn = sinf(rot * (float)DEG);
    int p[2][4][2];
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < 4; i++) {
            p[k][i][0] = POS_X + (int)lroundf(pts[k][i][0] * c - pts[k][i][1] * sn);
            p[k][i][1] = POS_Y + (int)lroundf(pts[k][i][0] * sn + pts[k][i][1] * c);
        }
    lv_color_t edge = ui_is_night(u) ? lv_color_black() : lv_color_white(), fillc = P(u, C_LINK);
    if (u->m->dr_lost) { edge = fillc; fillc = P(u, C_BG); }     /* position not trusted: hollow marker */
    for (int k = 1; k >= 0; k--) {
        lv_color_t c2 = k ? edge : fillc;
        ui_tri(s, p[k][0][0], p[k][0][1], p[k][1][0], p[k][1][1], p[k][2][0], p[k][2][1], c2);
        ui_tri(s, p[k][0][0], p[k][0][1], p[k][2][0], p[k][2][1], p[k][3][0], p[k][3][1], c2);
    }
}

/* Rotate the map source into the cached view, own position at its anchor: the view's corner farthest from it is
 * what the rotation has to cover. */
static bool build_view(ui_t *u, const ui_map_key_t *k, float up, float mpp, uint16_t bg)
{
    hal_img_t *rv = &u->rot_img;
    int mg = ui_px(ROT_MARGIN), ax = ui_px(POS_X) + mg, ay = ui_px(POS_Y) - ui_px(MAP_Y) + mg;
    if (!k->vector) {
        const ui_map_frame_t *f = u->m->frame;
        double e, n, c = cos(f->bearing_deg * DEG), sn = sin(f->bearing_deg * DEG);
        en(f->center, u->m->pos, &e, &n);
        float sx = f->img.w / 2.0f + (float)((e * c - n * sn) / f->m_per_px);
        float sy = f->img.h / 2.0f - (float)((e * sn + n * c) / f->m_per_px);
        u->rotate(&f->img, sx, sy, (int)lroundf((f->bearing_deg - up) * 10), f->m_per_px / mpp, rv, ax, ay, bg);
        return true;
    }
    /* north-up canvas centred on the own position, its radius reaching that corner at any rotation (MAPFORMAT 7.1):
     * 544 px on 240x320, 816 on 320x480, 1360 on 480x800 */
    enum { CANVAS_MAX = UI_PX_H_MAX == 800 ? 1360 : 816 };
    static LV_ATTRIBUTE_LARGE_RAM_ARRAY uint16_t px[CANVAS_MAX * CANVAS_MAX];   /* PSRAM on the device */
    double far = hypot(fmax(ax, rv->w - ax), fmax(ay, rv->h - ay));
    int side = ((int)ceil(far) * 2 + 15) / 16 * 16;
    if (side > CANVAS_MAX) side = CANVAS_MAX;
    hal_img_t canvas = { px, side, side, side };
    if (!u->map_vec(u->map_vec_ctx, u->m->pos, mpp, up, &canvas)) return false;
    u->rotate(&canvas, side / 2, side / 2, (int)lroundf(-up * 10), 1, rv, ax, ay, bg);
    return true;
}

void ui_draw_map(ui_t *u, lv_obj_t *s)
{
    ui_model_t *m = u->m;
    float target = m->heading_up ? m->heading_deg : 0, mpp = m->map_m_per_px > 0 ? m->map_m_per_px : 4;
    float up = target;                                  /* the bearing up on screen: the cached view's once it has one */
    hal_img_t *dst = &u->map_img;
    uint16_t bg = rgb565(P(u, C_BG));
    bool raster = m->map_src <= UI_MAP_KEPT, outside = false;
    const char *why = NULL;
    if ((raster && m->frame) || (m->map_src == UI_MAP_OSM_VECTOR && u->map_vec)) {
        ui_map_key_t k;
        memset(&k, 0, sizeof k);                        /* compared with memcmp: padding too */
        k.vector = !raster;
        k.mpp = mpp;
        k.bg = bg;
        k.night = ui_is_night(u);
        if (raster) {
            const ui_map_frame_t *f = m->frame;
            k.src = f->img.px; k.center = f->center; k.src_mpp = f->m_per_px; k.src_bearing = f->bearing_deg;
            double e, n, c = cos(f->bearing_deg * DEG), sn = sin(f->bearing_deg * DEG);
            en(f->center, m->pos, &e, &n);
            float sx = f->img.w / 2.0f + (float)((e * c - n * sn) / f->m_per_px);
            float sy = f->img.h / 2.0f - (float)((e * sn + n * c) / f->m_per_px);
            outside = sx < 0 || sy < 0 || sx >= f->img.w || sy >= f->img.h;
        }
        if (m->heading_up != u->rot_heading_up) { map_rot_reset(&u->rot); u->rot_heading_up = m->heading_up; }
        /* pan since the view was built, in screen pixels of its rotation */
        int mg = ui_px(ROT_MARGIN);
        double e, n, c = cos(u->rot.up_deg * DEG), sn = sin(u->rot.up_deg * DEG);
        en(u->rot_pos, m->pos, &e, &n);
        float dx = (float)((e * c - n * sn) / mpp), dy = (float)(-(e * sn + n * c) / mpp);
        bool out = fabsf(dx) > mg - 2 || fabsf(dy) > mg - 2;
        if (map_rot_step(&u->rot, u->now, target, !u->rot_ok || memcmp(&k, &u->rot_key, sizeof k) != 0, out)) {
            u->rot_ok = build_view(u, &k, u->rot.up_deg, mpp, bg);
            memcpy(&u->rot_key, &k, sizeof k);       /* with its padding, for the memcmp */
            u->rot_pos = m->pos;
            dx = dy = 0;
        }
        up = u->rot.up_deg;
        int ax = ui_px(POS_X), ay = ui_px(POS_Y) - ui_px(MAP_Y);
        if (u->rot_ok) u->rotate(&u->rot_img, ax + mg + dx, ay + mg + dy, 0, 1, dst, ax, ay, bg);
        else fill(dst, rgb565(P(u, C_MAP_BG)));
    } else if (m->map_src == UI_MAP_OSM_VECTOR) {
        fill(dst, rgb565(P(u, C_MAP_BG)));
        why = TX(VECTOR_TODO);
    } else {
        fill(dst, bg);
        if (m->map_src == UI_MAP_NONE) {
            static const ui_text_id_t r[] = { TX_NOMAP_WAIT_FIX, TX_NOMAP_NO_DATA, TX_NOMAP_LOADING, TX_NOMAP_WAIT_PHONE, TX_NOMAP_VERSION };
            why = ui_text[r[m->nomap]];
        } else why = TX(NOMAP_WAIT_PHONE);
    }
    lv_obj_t *cv = lv_canvas_create(s);
    lv_canvas_set_draw_buf(cv, u->map_buf);
    lv_obj_set_pos(cv, 0, ui_px(MAP_Y));
    if (m->route_n >= 2) {
        static lv_point_precise_t p[256];
        for (int i = 0; i < m->route_n; i++) p[i] = project(m->pos, up, mpp, m->route[i]);
        ui_line(s, p, m->route_n, 9, P(u, C_ON_ACCENT), true);   /* dark casing keeps the route off the map's roads */
        ui_line(s, p, m->route_n, 6, P(u, C_ACCENT), true);
    }
    own_arrow(u, s, m->heading_deg - up);               /* tilts a little while the view waits to turn */
    scale_bar(u, s, mpp);
    int by = u->top_b + 6;                              /* below whatever band holds the top */
    switch (ui_map_src(m)) {
    case UI_MAP_AMAP_SDK: badge(u, s, by, TX(AMAP), false); break;
    case UI_MAP_AMAP_STATIC: badge(u, s, by, TX(AMAP_STATIC), true); break;
    case UI_MAP_KEPT: badge(u, s, by, TX(MAP_KEPT), true); break;
    case UI_MAP_OSM_RASTER: case UI_MAP_OSM_VECTOR: badge(u, s, by, "OSM", false); break;
    default: break;
    }
    if (!m->heading_up) {                               /* north pointer */
        ui_txt(s, ui_f.lat18, P(u, C_ERR), 222, by + 46, AL_C, 0, "N");
        ui_tri(s, 222, by + 50, 216, by + 64, 228, by + 64, P(u, C_ERR));
    }
    if (outside) why = TX(OUTSIDE_MAP);
    if (why) {
        int w = ui_text_w(ui_f.cn16, why) + 12;
        ui_box(s, 6, by + 24, w, 24, P(u, C_BG));
        ui_txt(s, ui_f.cn16, P(u, C_FG), 12, by + 42, AL_L, 0, why);
    }
    /* top left, away from the own position and the scale bar it used to run into */
    if (m->map_src == UI_MAP_OSM_RASTER || m->map_src == UI_MAP_OSM_VECTOR) {
        const char *credit = "© OpenStreetMap contributors";
        ui_box(s, 8, by, ui_text_w(ui_f.lat13, credit) + 8, 20, P(u, C_BG));
        ui_txt(s, ui_f.lat13, P(u, C_FG2), 12, by + 13, AL_L, 0, credit);
    }
    int y = MAP_BOTTOM;
    cell_sep(u, s, 0, y, UI_W, 2);
    ui_box(s, 0, y + 2, UI_W, 62, P(u, C_BG));
    draw_cell(u, s, 0, y + 2, 118, 62, m->map_cells[0], NUM34, false);
    cell_sep(u, s, 118, y + 2, 2, 62);
    draw_cell(u, s, 120, y + 2, 120, 62, m->map_cells[1], NUM34, false);
}

/* ---- climb ---- */
void ui_draw_climb(ui_t *u, lv_obj_t *s)
{
    ui_model_t *m = u->m;
    char b[48];
    int d = u->top_b - 24;                              /* a band above: the header moves down, the profile gives way */
    snprintf(b, sizeof b, TX(CLIMB_N), m->climb_idx, m->climb_count);
    ui_txt(s, ui_f.cn16, P(u, C_FG), 8, 46 + d, AL_L, 0, b);
    snprintf(b, sizeof b, TX(CLIMB_SUMMARY), m->climb_len_m / 1000, m->climb_avg_grade);
    ui_txt(s, ui_f.cn14, P(u, C_FG), 232, 46 + d, AL_R, 0, b);
    int n = m->profile_n, b0 = UI_H - 320 - d, base = 170 + UI_H - 320;   /* the extra height goes to the profile */
    if (n >= 2) {
        float lo = m->profile[0], hi = lo, seg = m->climb_len_m / (n - 1);
        for (int i = 1; i < n; i++) { lo = fminf(lo, m->profile[i]); hi = fmaxf(hi, m->profile[i]); }
        float k = hi > lo ? (100 + b0) / (hi - lo) : 0, dx = 224.0f / (n - 1);
        lv_point_precise_t edge[UI_MAX_PROFILE];
        for (int i = 0; i < n; i++) edge[i] = (lv_point_precise_t){ 8 + i * dx, base - 4 - (m->profile[i] - lo) * k };
        for (int i = 0; i + 1 < n; i++) {
            lv_color_t c = lv_color_hex(ui_zone_rgb[grade_level((m->profile[i + 1] - m->profile[i]) / seg * 100)]);
            int x0 = (int)edge[i].x, x1 = (int)edge[i + 1].x, y0 = (int)edge[i].y, y1 = (int)edge[i + 1].y;
            ui_tri(s, x0, base, x0, y0, x1, y1, c);
            ui_tri(s, x0, base, x1, y1, x1, base, c);
            lv_point_precise_t v[] = { { x1, base }, { x1, y1 } };
            ui_line(s, v, 2, 1, P(u, C_FG), false);
        }
        ui_line(s, edge, n, 2, P(u, C_FG), false);
        int px = 8 + (int)(224 * fminf(m->climb_done_m / m->climb_len_m, 1));
        lv_point_precise_t mk[] = { { px, base }, { px, 64 + d } };
        ui_line(s, mk, 2, 2, P(u, C_FG), false);
        ui_tri(s, px - 9, base - 19, px + 9, base - 19, px, base - 36, lv_color_white());
        ui_tri(s, px - 8, base - 20, px + 8, base - 20, px, base - 34, P(u, C_LINK));
    }
    ui_box(s, 8, base, 224, 2, P(u, C_FG));
    cell_sep(u, s, 0, base + 8, UI_W, 2);
    draw_cell(u, s, 0, base + 10, 118, 68, UI_F_CLIMB_DIST_LEFT, NUM34, false);
    draw_cell(u, s, 120, base + 10, 120, 68, UI_F_CLIMB_ASCENT_LEFT, NUM34, false);
    cell_sep(u, s, 0, base + 78, UI_W, 2);
    draw_cell(u, s, 0, base + 80, 118, 70, UI_F_GRADE, NUM34, false);
    draw_cell(u, s, 120, base + 80, 120, 70, UI_F_CLIMB_GRADE_LEFT, NUM34, false);
    cell_sep(u, s, 118, base + 10, 2, 140);
}

/* ---- laps ---- */
void ui_draw_laps(ui_t *u, lv_obj_t *s)
{
    ui_model_t *m = u->m;
    lv_color_t fg = P(u, C_FG);
    char b[32];
    int d = u->top_b - 24;                              /* a band above: all moves down, the table shows fewer laps */
    snprintf(b, sizeof b, TX(LAP_HEAD), m->n_laps + 1);
    ui_txt(s, ui_f.cn16, P(u, C_FG2), 6, 42 + d, AL_L, 0, b);
    ui_field_format(UI_F_LAP_TIME, m->val[UI_F_LAP_TIME], b, sizeof b, NULL);
    ui_txt(s, ui_num[NUM52], P(u, C_NUM), 120, 90 + d, AL_C, 236, b);
    cell_sep(u, s, 0, 98 + d, UI_W, 2);
    draw_cell(u, s, 0, 100 + d, 118, 64, UI_F_LAP_DISTANCE, NUM34, false);
    cell_sep(u, s, 118, 100 + d, 2, 64);
    draw_cell(u, s, 120, 100 + d, 120, 64, UI_F_LAP_AVG_POWER, NUM34, false);
    ui_box(s, 0, 164 + d, UI_W, 2, P(u, C_LINE));
    ui_box(s, 0, 166 + d, UI_W, 24, fg);
    lv_color_t inv = P(u, C_BG);
    ui_txt(s, ui_f.cn14, inv, 20, 184 + d, AL_C, 30, TX(COL_LAP));
    ui_txt(s, ui_f.cn14, inv, 86, 184 + d, AL_R, 50, TX(COL_TIME));
    ui_txt(s, ui_f.cn14, inv, 150, 184 + d, AL_R, 50, TX(COL_DIST));
    ui_txt(s, ui_f.cn14, inv, 232, 184 + d, AL_R, 60, TX(COL_AVG_POWER));
    int rows = (UI_H - 212 - d) / 26 + 1;                   /* 5 on 240x320, 6 on 320x480 */
    for (int i = 0; i < rows && i < m->n_laps; i++) {
        const ui_lap_t *l = &m->laps[m->n_laps - 1 - i];
        int base = 212 + d + 26 * i;
        snprintf(b, sizeof b, "%d", m->n_laps - i);
        ui_txt(s, ui_f.lat18, fg, 20, base, AL_C, 30, b);
        snprintf(b, sizeof b, "%u:%02u", (unsigned)(l->time_s / 60), (unsigned)(l->time_s % 60));
        ui_txt(s, ui_f.lat18, fg, 86, base, AL_R, 60, b);
        snprintf(b, sizeof b, "%.2f", l->dist_m / 1000);
        ui_txt(s, ui_f.lat18, fg, 150, base, AL_R, 60, b);
        snprintf(b, sizeof b, "%.0f", l->avg_power_w);
        ui_txt(s, ui_f.lat18, fg, 232, base, AL_R, 60, b);
        if (i < rows - 1) ui_box(s, 0, base + 7, UI_W, 2, P(u, C_LINE));
    }
}
