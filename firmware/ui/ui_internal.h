/* Shared between the UI files only. */
#ifndef OPENRIDE_UI_INTERNAL_H
#define OPENRIDE_UI_INTERNAL_H
#include <math.h>
#include "ui.h"
#include "key5.h"
#include "map_rot.h"

/* What the cached map view was built from: any difference builds it again (core/map_rot.h). */
typedef struct {
    const uint16_t *src;          /* raster frame pixels, NULL for the vector map */
    ui_pt_t center;
    float src_mpp, src_bearing, mpp;
    uint16_t bg;
    bool vector, night;
} ui_map_key_t;

/* User-visible text: one table (text.def), also the source of the Chinese font subsets (ui.md §14.3). */
typedef enum {
#define T(id, s) TX_##id,
#include "text.def"
#undef T
    TX_COUNT
} ui_text_id_t;
extern const char *const ui_text[TX_COUNT];
#define TX(id) ui_text[TX_##id]

/* Palette, ui.md §13 (docs/design/visual.md). Indices into theme_day / theme_night. Named by meaning: ACCENT is the
 * brand orange: the route, turns and the selection, and at night also the readouts (NUM); LINK (blue) is the own
 * position and connections; WARN / ERR are yellow and crimson, never the accent's hue. CARD is the night data block. */
typedef enum { C_BG, C_FG, C_FG2, C_LINE, C_ACCENT, C_ON_ACCENT, C_LINK, C_OK, C_WARN, C_WARN_TXT, C_ERR, C_MAP_BG, C_CARD,
               C_NUM, C_N } ui_color_t;

/* State colours by level 1-7: heart rate and power zones (Z1-Z5 shared, power adds Z6, Z7, light.md §3) and the grade
 * bands (ui_grade_level). Day: the whole cell takes the colour under near-black digits; night: a chip and a bar. */
extern const uint32_t ui_zone_rgb[8];

/* Layout (ui.md §1.1). Every coordinate in ui/ is in units of the 240-wide layout; the helpers below turn them into
 * pixels. On 240x320 a unit is a pixel and the screen is 320 units tall. On the 3.5" 320x480 panel a unit is 4/3 px
 * and the screen is 360 units tall: the same parts, 4/3 larger, with 40 more units of height that the pages use (more
 * rows, a taller map). 480x800 uses 2 px per unit and is 400 units tall. Pages that stand at the bottom are placed from UI_H, not from a fixed y. */
typedef struct { int w_px, h_px, h; float k; } ui_geo_t;
extern ui_geo_t ui_geo;
#define UI_W 240
#define UI_H (ui_geo.h)
static inline int ui_px(float v) { return (int)lroundf(v * ui_geo.k); }
void ui_layout_for(int w_px, int h_px);   /* ui_create calls it with the display's resolution */

/* Fonts, ui.md §14.1, named by their size on 240x320; on 320x480 each slot holds the font 4/3 as large (gen_fonts.py
 * SMALL / LARGE), 2x for WVGA. Digits are bold condensed; Latin likewise; Chinese has one weight. */
enum { NUM30, NUM34, NUM40, NUM44, NUM52, NUM56, NUM72, NUM80, NUM_N };
typedef struct {
    const lv_font_t *num[NUM_N];
    const lv_font_t *lat13, *lat14, *lat16, *lat18;
    const lv_font_t *cn14, *cn16, *cn20, *cn24;   /* cn16 is the full table (ui_fonts_init), the others subsets */
} ui_fontset_t;
extern ui_fontset_t ui_f;
#define ui_num (ui_f.num)

typedef enum { AL_L, AL_C, AL_R } ui_align_t;

/* Overlays. Priority, higher first (ui.md §11); a plugin WARNING queues before an INFO. */
enum { PRIO_PLUGIN_INFO, PRIO_PLUGIN_WARNING, PRIO_NOTIFICATION, PRIO_DEVICE, PRIO_TURN, PRIO_SAFETY };
typedef struct {
    uint32_t id;
    uint8_t prio;
    bool card;
    char title[49], text[193];
    uint32_t show_ms;             /* banners: how long to stay once shown; cards: 0 = until a key */
    uint32_t until_ms;            /* set when first drawn, so a queued banner still gets its full time */
    uint32_t left_s;              /* countdown last drawn */
    bool plugin;
} ui_item_t;

#define UI_QUEUE 8
#define UI_DISMISSED 8
#define ROT_MARGIN 24             /* units of pan around the cached map view before it is built again */

struct ui {
    lv_display_t *disp;
    ui_model_t *m;
    rec_t *rec;
    rec_actions_t pending;
    ui_rotate_fn rotate;
    ui_map_vec_fn map_vec;
    void *map_vec_ctx;
    ui_screen_t scr;
    int page;                     /* ring index */
    int cursor, scroll;           /* lists */
    bool booted;
    rec_state_t last_rec;         /* to follow recording state changes (sync_screen) */
    ui_screen_t menu_from;        /* where K1 in the quick menu goes back to */
    bool stop_nav;                /* quick menu asked to stop navigation, for the owner */
    uint32_t now;
    /* keys */
    uint32_t down_ms[UI_KEYS];
    bool down[UI_KEYS], long_fired[UI_KEYS];
    uint32_t repeat_ms[UI_KEYS];
    key5_t k5;                    /* K5 goes through its own short / double / long classifier */
    int key_action;               /* K5 action for the owner (ui_take_key_action) */
    /* overlays */
    ui_item_t queue[UI_QUEUE];
    int n_queue;
    uint32_t dismissed[UI_DISMISSED];
    int n_dismissed;
    /* model changes that raise banners by themselves (follow_model) */
    ui_phone_t last_phone;
    ui_sens_state_t last_sens[UI_SENS_N];
    ui_nav_t last_nav;
    /* screen sleep (ui.md §3.2) */
    uint32_t input_ms;            /* last key or wake */
    uint32_t off_ms;              /* when the screen went off */
    uint32_t last_card;           /* a new card wakes the screen, the same one does not */
    uint32_t low3_since;          /* 3 % countdown start, 0 = not running */
    bool low3_fired;
    bool warned20;
    /* map */
    lv_draw_buf_t *map_buf;
    hal_img_t map_img;
    /* the map rotated once and panned until map_rot_step asks again (MAPFORMAT 7.6) */
    map_rot_t rot;
    lv_draw_buf_t *rot_buf;
    hal_img_t rot_img;            /* map_img plus ui_px(ROT_MARGIN) on each side */
    ui_pt_t rot_pos;              /* own position it was built around */
    ui_map_key_t rot_key;
    bool rot_ok;                  /* it holds a map (the vector map may have nothing there) */
    bool rot_heading_up;
    int top_b;                    /* bottom of the band at the top of this frame (24: none); the page starts below it */
    uint32_t band_ms;             /* last frame that had a band: its page keeps the room for BAND_HOLD_MS after */
    int band_page;
    /* side bar */
    enum { SIDE_NONE, SIDE_RADAR, SIDE_ROUTE, SIDE_ZONES } side;   /* what the last frame showed */
    uint32_t radar_ms;            /* last frame with a car: the radar stays for SIDE_RADAR_HOLD_MS after */
    bool radar_seen;
    const lv_color_t *pal;
};

/* Drawing helpers, all in screen coordinates. txt takes the baseline y like the mockup SVGs. */
lv_obj_t *ui_box(lv_obj_t *par, int x, int y, int w, int h, lv_color_t c);
lv_obj_t *ui_frame(lv_obj_t *par, int x, int y, int w, int h, int border, lv_color_t c);
lv_obj_t *ui_txt(lv_obj_t *par, const lv_font_t *f, lv_color_t c, int x, int base, ui_align_t al, int w, const char *s);
void ui_tri(lv_obj_t *par, int x0, int y0, int x1, int y1, int x2, int y2, lv_color_t c);
void ui_line(lv_obj_t *par, const lv_point_precise_t *p, int n, int width, lv_color_t c, bool round);
void ui_tag(lv_obj_t *par, int x, int y, int w, const char *s);       /* inverse key label */
int ui_text_w(const lv_font_t *f, const char *s);                    /* in units */
int ui_line_h(const lv_font_t *f);                                     /* in units */
bool ui_shape_area(lv_obj_t *o, lv_area_t *a);   /* a line or triangle's extent in pixels; false for other objects */

/* Pages */
void ui_draw_status(ui_t *u, lv_obj_t *scr);
void ui_draw_cells(ui_t *u, lv_obj_t *scr, int x, int y, int w, int h, const uint8_t *fields, int n);
void ui_draw_map(ui_t *u, lv_obj_t *scr);
void ui_draw_climb(ui_t *u, lv_obj_t *scr);
void ui_draw_laps(ui_t *u, lv_obj_t *scr);
void ui_turn_arrow(lv_obj_t *par, int type, int x, int y, float scale, lv_color_t c);
const char *ui_turn_text(int type);

/* Base map on screen: a phone frame is a kept one once the phone is gone (ui.md §3.2 手机断开). */
static inline ui_map_src_t ui_map_src(const ui_model_t *m)
{
    return m->phone != UI_PHONE_CONNECTED && m->map_src <= UI_MAP_OSM_RASTER ? UI_MAP_KEPT : m->map_src;
}

/* Off route in any form; one episode for the off-route card and the 离路线 field (ui.md §8). */
static inline bool ui_off_route(const ui_model_t *m)
{
    return m->nav == UI_NAV_OFF_ROUTE || m->nav == UI_NAV_REROUTING || m->nav == UI_NAV_REROUTE_FAILED || m->nav == UI_NAV_SELF_OFF;
}

/* Following a route with the next maneuver within d metres (turn card 100 m, turn banner 500 m, ui.md §8). */
#define UI_TURN_CARD_M   100
#define UI_TURN_BANNER_M 500
static inline bool ui_turn_within(const ui_model_t *m, float d)
{
    return (m->nav == UI_NAV_ACTIVE || m->nav == UI_NAV_SELF) && !isnan(m->turn_dist_m) && m->turn_dist_m <= d;
}

static inline lv_color_t P(const ui_t *u, ui_color_t c) { return u->pal[c]; }
bool ui_is_night(const ui_t *u);

#endif
