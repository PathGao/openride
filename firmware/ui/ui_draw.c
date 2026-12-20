/* Drawing helpers, palette, text table and fonts. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "ui_internal.h"

const char *const ui_text[TX_COUNT] = {
#define T(id, s) s,
#include "text.def"
#undef T
};

LV_FONT_DECLARE(ui_font_num30) LV_FONT_DECLARE(ui_font_num34) LV_FONT_DECLARE(ui_font_num40) LV_FONT_DECLARE(ui_font_num44)
LV_FONT_DECLARE(ui_font_num52) LV_FONT_DECLARE(ui_font_num56) LV_FONT_DECLARE(ui_font_num72) LV_FONT_DECLARE(ui_font_num80)
LV_FONT_DECLARE(ui_font_num45) LV_FONT_DECLARE(ui_font_num53) LV_FONT_DECLARE(ui_font_num59) LV_FONT_DECLARE(ui_font_num69)
LV_FONT_DECLARE(ui_font_num75) LV_FONT_DECLARE(ui_font_num96) LV_FONT_DECLARE(ui_font_num107)
LV_FONT_DECLARE(ui_font_lat13) LV_FONT_DECLARE(ui_font_lat14) LV_FONT_DECLARE(ui_font_lat16) LV_FONT_DECLARE(ui_font_lat18)
LV_FONT_DECLARE(ui_font_lat17) LV_FONT_DECLARE(ui_font_lat19) LV_FONT_DECLARE(ui_font_lat21) LV_FONT_DECLARE(ui_font_lat24)
LV_FONT_DECLARE(ui_font_cn14) LV_FONT_DECLARE(ui_font_cn20) LV_FONT_DECLARE(ui_font_cn24)
LV_FONT_DECLARE(ui_font_cn19) LV_FONT_DECLARE(ui_font_cn27) LV_FONT_DECLARE(ui_font_cn32)

/* 240x320 and 320x480 (tools/gen_fonts.py SMALL, LARGE); cn16 is filled in by ui_fonts_init. */
static const ui_fontset_t small_set = {
    { &ui_font_num30, &ui_font_num34, &ui_font_num40, &ui_font_num44, &ui_font_num52, &ui_font_num56, &ui_font_num72, &ui_font_num80 },
    &ui_font_lat13, &ui_font_lat14, &ui_font_lat16, &ui_font_lat18, &ui_font_cn14, NULL, &ui_font_cn20, &ui_font_cn24,
};
static const ui_fontset_t large_set = {
    { &ui_font_num40, &ui_font_num45, &ui_font_num53, &ui_font_num59, &ui_font_num69, &ui_font_num75, &ui_font_num96, &ui_font_num107 },
    &ui_font_lat17, &ui_font_lat19, &ui_font_lat21, &ui_font_lat24, &ui_font_cn19, NULL, &ui_font_cn27, &ui_font_cn32,
};
#ifdef OPENRIDE_WVGA
LV_FONT_DECLARE(ui_font_num60) LV_FONT_DECLARE(ui_font_num68) LV_FONT_DECLARE(ui_font_num88) LV_FONT_DECLARE(ui_font_num104)
LV_FONT_DECLARE(ui_font_num112) LV_FONT_DECLARE(ui_font_num144) LV_FONT_DECLARE(ui_font_num160)
LV_FONT_DECLARE(ui_font_lat26) LV_FONT_DECLARE(ui_font_lat28) LV_FONT_DECLARE(ui_font_lat32) LV_FONT_DECLARE(ui_font_lat36)
LV_FONT_DECLARE(ui_font_cn28) LV_FONT_DECLARE(ui_font_cn40) LV_FONT_DECLARE(ui_font_cn48)
static const ui_fontset_t wvga_set = {
    { &ui_font_num60, &ui_font_num68, &ui_font_num80, &ui_font_num88, &ui_font_num104, &ui_font_num112, &ui_font_num144, &ui_font_num160 },
    &ui_font_lat26, &ui_font_lat28, &ui_font_lat32, &ui_font_lat36, &ui_font_cn28, NULL, &ui_font_cn40, &ui_font_cn48,
};
#endif
ui_fontset_t ui_f;
ui_geo_t ui_geo = { 240, 320, 320, 1.0f };
static const lv_font_t *full;

int ui_full_font_px(int panel_w) { return panel_w == 480 ? 32 : panel_w >= 320 ? 21 : 16; }

bool ui_fonts_init(const void *const bin[], const uint32_t size[], int n)
{
    lv_font_t *prev = NULL;
    for (int i = 0; i < n; i++) {
        lv_font_t *f = lv_binfont_create_from_buffer((void *)bin[i], size[i]);
        if (!f) return false;
        if (prev) prev->fallback = f; else full = f;
        prev = f;
    }
    return full != NULL;
}

/* Coordinates remain 240 units wide, even on the 480x800 panel. */
void ui_layout_for(int w_px, int h_px)
{
    ui_f = w_px >= 320 ? large_set : small_set;
#ifdef OPENRIDE_WVGA
    if (w_px == 480) ui_f = wvga_set;
#endif
    ui_f.cn16 = full;
    ui_geo.k = (float)w_px / UI_W;
    ui_geo.w_px = w_px;
    ui_geo.h_px = h_px;
    ui_geo.h = (int)lroundf(h_px / ui_geo.k);
}

/* Edges are rounded, not sizes, so boxes that touch in units touch in pixels. */
lv_obj_t *ui_box(lv_obj_t *par, int x, int y, int w, int h, lv_color_t c)
{
    lv_obj_t *o = lv_obj_create(par);
    lv_obj_remove_style_all(o);
    int x0 = ui_px(x), y0 = ui_px(y);
    lv_obj_set_pos(o, x0, y0);
    lv_obj_set_size(o, ui_px(x + w) - x0, ui_px(y + h) - y0);
    lv_obj_set_style_bg_color(o, c, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return o;
}

lv_obj_t *ui_frame(lv_obj_t *par, int x, int y, int w, int h, int border, lv_color_t c)
{
    lv_obj_t *o = ui_box(par, x, y, w, h, c);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(o, ui_px(border), 0);
    lv_obj_set_style_border_color(o, c, 0);
    return o;
}

static int text_w_px(const lv_font_t *f, const char *s)
{
    lv_point_t p;
    lv_text_get_size(&p, s, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p.x;
}

int ui_text_w(const lv_font_t *f, const char *s) { return (int)ceilf(text_w_px(f, s) / ui_geo.k); }
int ui_line_h(const lv_font_t *f) { return (int)ceilf(f->line_height / ui_geo.k); }

lv_obj_t *ui_txt(lv_obj_t *par, const lv_font_t *f, lv_color_t c, int x, int base, ui_align_t al, int w, const char *s)
{
    lv_obj_t *l = lv_label_create(par);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_text(l, s);
    int wp = w <= 0 ? text_w_px(f, s) : ui_px(w), xp = ui_px(x);
    if (w > 0) lv_obj_set_size(l, wp, f->line_height);   /* one line; too long ends in "…" */
    lv_obj_set_style_text_align(l, al == AL_L ? LV_TEXT_ALIGN_LEFT : al == AL_C ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_RIGHT, 0);
    int left = al == AL_L ? xp : al == AL_C ? xp - wp / 2 : xp - wp;
    lv_obj_set_pos(l, left, ui_px(base) - (f->line_height - f->base_line));
    return l;
}

/* Vector shapes: an object covering the screen that draws its primitives on LV_EVENT_DRAW_MAIN. */
typedef struct { bool tri; int n, width; bool round; lv_color_t c; lv_point_precise_t p[]; } shape_t;

static void shape_draw(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target(e);
    shape_t *s = lv_obj_get_user_data(o);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    int ox = a.x1, oy = a.y1;
    if (s->tri) {
        lv_draw_triangle_dsc_t d;
        lv_draw_triangle_dsc_init(&d);
        d.color = s->c;
        for (int i = 0; i < 3; i++) { d.p[i].x = s->p[i].x + ox; d.p[i].y = s->p[i].y + oy; }
        lv_draw_triangle(layer, &d);
        return;
    }
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = s->c; d.width = s->width; d.round_start = d.round_end = s->round;
    for (int i = 0; i + 1 < s->n; i++) {
        d.p1.x = s->p[i].x + ox; d.p1.y = s->p[i].y + oy;
        d.p2.x = s->p[i + 1].x + ox; d.p2.y = s->p[i + 1].y + oy;
        lv_draw_line(layer, &d);
    }
}

bool ui_shape_area(lv_obj_t *o, lv_area_t *a)
{
    bool shape = false;
    for (uint32_t i = 0; i < lv_obj_get_event_count(o); i++) shape |= lv_event_dsc_get_cb(lv_obj_get_event_dsc(o, i)) == shape_draw;
    if (!shape) return false;
    const shape_t *s = lv_obj_get_user_data(o);
    int r = s->tri ? 0 : (s->width + 1) / 2;
    *a = (lv_area_t){ INT16_MAX, INT16_MAX, INT16_MIN, INT16_MIN };
    for (int i = 0; i < s->n; i++) {
        a->x1 = LV_MIN(a->x1, (int)s->p[i].x - r); a->y1 = LV_MIN(a->y1, (int)s->p[i].y - r);
        a->x2 = LV_MAX(a->x2, (int)s->p[i].x + r); a->y2 = LV_MAX(a->y2, (int)s->p[i].y + r);
    }
    return true;
}

static void shape_free(lv_event_t *e) { free(lv_obj_get_user_data(lv_event_get_target(e))); }

static void shape(lv_obj_t *par, shape_t *s)
{
    lv_obj_t *o = lv_obj_create(par);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, 0, 0);
    lv_obj_set_size(o, lv_pct(100), lv_pct(100));
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_user_data(o, s);
    lv_obj_add_event_cb(o, shape_draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(o, shape_free, LV_EVENT_DELETE, NULL);
}

/* Coordinates are relative to the parent's top-left corner. */
void ui_tri(lv_obj_t *par, int x0, int y0, int x1, int y1, int x2, int y2, lv_color_t c)
{
    shape_t *s = malloc(sizeof *s + 3 * sizeof(lv_point_precise_t));
    s->tri = true; s->n = 3; s->c = c;
    s->p[0] = (lv_point_precise_t){ ui_px(x0), ui_px(y0) };
    s->p[1] = (lv_point_precise_t){ ui_px(x1), ui_px(y1) };
    s->p[2] = (lv_point_precise_t){ ui_px(x2), ui_px(y2) };
    shape(par, s);
}

void ui_line(lv_obj_t *par, const lv_point_precise_t *p, int n, int width, lv_color_t c, bool round)
{
    shape_t *s = malloc(sizeof *s + n * sizeof(lv_point_precise_t));
    s->tri = false; s->n = n; s->width = width > 1 ? ui_px(width) : width; s->round = round; s->c = c;
    for (int i = 0; i < n; i++) s->p[i] = (lv_point_precise_t){ p[i].x * ui_geo.k, p[i].y * ui_geo.k };
    shape(par, s);
}

void ui_tag(lv_obj_t *par, int x, int y, int w, const char *s)
{
    ui_box(par, x, y, w, 24, lv_color_black());
    ui_txt(par, ui_f.cn16, lv_color_white(), x + w / 2, y + 18, AL_C, w, s);
}

/* Turn arrows on a 48x48 grid around (x, y) = top-left, scaled. Right turn as in the mockups. */
void ui_turn_arrow(lv_obj_t *par, int type, int x, int y, float k, lv_color_t c)
{
#define X(v) (x + (int)((v) * k))
#define Y(v) (y + (int)((v) * k))
    int w = (int)(6 * k + 0.5f);
    /* Square-capped polylines leave a notch on the outside of each bend, so every bend is drawn as two
     * segments that each run half the stroke width (3 grid units) past the corner. */
    if (type == UI_TURN_LEFT || type == UI_TURN_RIGHT) {
        bool r = type == UI_TURN_RIGHT;
        int sx = r ? 19 : 39, hx = r ? 44 : 14, bx = r ? 30 : 28;     /* stem x, head tip x, head base x */
        lv_point_precise_t stem[] = { { X(sx), Y(40) }, { X(sx), Y(21) } };
        lv_point_precise_t arm[] = { { X(r ? sx - 3 : sx + 3), Y(24) }, { X(bx), Y(24) } };
        ui_line(par, stem, 2, w, c, false);
        ui_line(par, arm, 2, w, c, false);
        ui_tri(par, X(bx), Y(8), X(hx), Y(24), X(bx), Y(40), c);
    } else if (type == UI_TURN_UTURN) {
        lv_point_precise_t up[] = { { X(32), Y(40) }, { X(32), Y(11) } };
        lv_point_precise_t over[] = { { X(35), Y(14) }, { X(15), Y(14) } };
        lv_point_precise_t down[] = { { X(18), Y(11) }, { X(18), Y(26) } };
        ui_line(par, up, 2, w, c, false);
        ui_line(par, over, 2, w, c, false);
        ui_line(par, down, 2, w, c, false);
        ui_tri(par, X(8), Y(26), X(28), Y(26), X(18), Y(40), c);
    } else if (type == UI_TURN_ARRIVE) {
        lv_point_precise_t p[] = { { X(16), Y(42) }, { X(16), Y(6) } };
        ui_line(par, p, 2, w, c, false);
        ui_tri(par, X(16), Y(6), X(40), Y(14), X(16), Y(22), c);
    } else {
        lv_point_precise_t p[] = { { X(24), Y(42) }, { X(24), Y(20) } };
        ui_line(par, p, 2, w, c, false);
        ui_tri(par, X(10), Y(22), X(24), Y(4), X(38), Y(22), c);
    }
#undef X
#undef Y
}

const char *ui_turn_text(int type)
{
    switch (type) {
    case UI_TURN_LEFT: return TX(TURN_LEFT);
    case UI_TURN_RIGHT: return TX(TURN_RIGHT);
    case UI_TURN_UTURN: return TX(TURN_UTURN);
    case UI_TURN_ARRIVE: return TX(TURN_ARRIVE);
    default: return TX(TURN_STRAIGHT);
    }
}
