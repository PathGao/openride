/* UI behaviour without a window: glyph coverage of the text table, the layout file, and the key rules
 * of ui.md §4 (destructive confirmations, laps, power off) and §11 (cards). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "sim.h"
#include "ui_internal.h"
#include "selftest.h"
#include "src/misc/lv_text_private.h"

static ui_model_t m;
static rec_t rec;
static ui_t *u;
static uint32_t vt;
static uint16_t fb[UI_PX_W_MAX * UI_PX_H_MAX];

static uint32_t vtick(void) { return vt; }
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) { lv_display_flush_ready(d); }
static void advance(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 50) { vt += 50; ui_tick(u, vt); } }
static void press(ui_key_t k, uint32_t hold) { ui_key(u, k, true, vt); advance(hold); ui_key(u, k, false, vt); advance(100); }
static void tap(ui_key_t k) { press(k, 100); }
static bool shown(const char *text);

static void fresh(rec_state_t s)
{
    sim_fixture(&m);
    rec_init(&rec);
    rec.state = s;
    u = ui_create(lv_display_get_default(), &m, &rec);
    ui_boot_done(u, vt);
    ui_refresh(u);
    ui_take_rec_actions(u);
}

/* Every character of the text table and the field names is in each Chinese font (ui.md §14.3). */
static bool has_all(const lv_font_t *f, const char *s)
{
    for (uint32_t i = 0; s[i];) {
        uint32_t cp = lv_text_encoded_next(s, &i);
        lv_font_glyph_dsc_t g;
        if (cp >= 0x20 && !lv_font_get_glyph_dsc(f, &g, cp, 0)) { printf("missing U+%04X in \"%s\"\n", (unsigned)cp, s); return false; }
    }
    return true;
}

static void glyphs(void)
{
    const lv_font_t *fonts[] = { ui_f.cn14, ui_f.cn16, ui_f.cn20, ui_f.cn24 };
    for (int f = 0; f < 4; f++) {
        for (int i = 0; i < TX_COUNT; i++) CHECK(has_all(fonts[f], ui_text[i]));
        for (int i = 0; i < UI_F_COUNT; i++) CHECK(has_all(fonts[f], ui_fields[i].name) && has_all(fonts[f], ui_fields[i].unit));
    }
    CHECK_EQ(ui_px(UI_W), ui_geo.w_px);
    CHECK_EQ(ui_px(UI_H), ui_geo.h_px);
    if (ui_geo.w_px == 480) CHECK(has_all(ui_f.cn16, "Povoação de Sam Ka"));
    CHECK(has_all(ui_f.cn16, "♥□©"));
    CHECK(has_all(ui_f.lat13, "© OpenStreetMap contributors"));
    CHECK(has_all(ui_num[NUM30], "0123456789.:-/"));
}

static void layout(void)
{
    ui_layout_t l;
    int line;
    CHECK(ui_layout_parse("{\"version\":1,\"pages\":[{\"cells\":2,\"fields\":[\"speed\",\"plugin:a/b\"]},"
                          "{\"cells\":1,\"fields\":[\"plugin:a/b\"]}]}", &l, &line) == UI_LAYOUT_OK);
    CHECK(l.n_pages == 2 && l.page[0].n == 2 && l.page[0].field[0] == UI_F_SPEED);
    CHECK(l.n_plugins == 1 && l.page[0].field[1] == UI_F_PLUGIN0 && l.page[1].field[0] == UI_F_PLUGIN0 && !strcmp(l.plugin_ref[0], "plugin:a/b"));
    CHECK(ui_layout_parse("{\"version\":1,\"pages\":[\n{\"cells\":1,\n\"fields\":[\"sped\"]}]}", &l, &line) == UI_LAYOUT_UNKNOWN_FIELD);
    CHECK_EQ(line, 3);
    CHECK(l.n_pages == 3);                                           /* the built-in default */
    CHECK(ui_layout_parse("{\"version\":1,\n\"pages\":[\n{\"cells\":1 \"fields\":[]}]}", &l, &line) == UI_LAYOUT_SYNTAX);
    CHECK_EQ(line, 3);
    CHECK(ui_layout_parse("{\"version\":1,\"pages\":[{\"cells\":7,\"fields\":[\"speed\",\"speed\",\"speed\",\"speed\",\"speed\",\"speed\",\"speed\"]}]}",
                          &l, &line) == UI_LAYOUT_CELL_COUNT);
    CHECK(ui_layout_parse("{\"version\":1,\"pages\":[{\"cells\":2,\"fields\":[\"speed\"]}]}", &l, &line) == UI_LAYOUT_CELL_COUNT);
    CHECK(ui_layout_parse("{\"version\":2,\"pages\":[]}", &l, &line) == UI_LAYOUT_VERSION);
    for (int i = 0; i < UI_F_COUNT; i++) CHECK_EQ(ui_field_by_key(ui_fields[i].key), i);   /* keys are unique */
}

static void format(void)
{
    char b[16];
    const char *unit = "m";
    ui_field_format(UI_F_DIST_TO_TURN, 1200, b, sizeof b, &unit);
    CHECK(!strcmp(b, "1.2") && !strcmp(unit, "km"));
    ui_field_format(UI_F_TIMER_TIME, 6128, b, sizeof b, NULL);
    CHECK(!strcmp(b, "1:42:08"));
    ui_field_format(UI_F_TIMER_TIME, 252, b, sizeof b, NULL);
    CHECK(!strcmp(b, "4:12"));
    ui_field_format(UI_F_DISTANCE, 123.456f, b, sizeof b, NULL);
    CHECK(!strcmp(b, "123.5"));
    ui_field_format(UI_F_HR, NAN, b, sizeof b, NULL);
    CHECK(!strcmp(b, "--"));
}

/* Ending saves at once, there is no discard (ui.md §3.2, §4 rule 4): pause page K3 -> saving -> summary. */
static void end_saves(void)
{
    fresh(REC_PAUSED);
    tap(UI_K4);                                                     /* resume */
    CHECK(rec.state == REC_ACTIVE && ui_screen(u) == UI_SCR_RING);
    tap(UI_K4);
    CHECK(rec.state == REC_PAUSED && ui_screen(u) == UI_SCR_PAUSE);
    tap(UI_K3);
    rec_actions_t a = ui_take_rec_actions(u);
    CHECK(a.save && rec.state == REC_SAVING && shown("正在保存…"));
    tap(UI_K3); tap(UI_K4);
    CHECK(!ui_take_rec_actions(u).save);                            /* keys do nothing while saving */
    rec_step(&rec, REC_EV_SAVED, &a);
    ui_refresh(u);
    CHECK(rec.state == REC_IDLE && ui_screen(u) == UI_SCR_END && shown("骑行已保存"));
    tap(UI_K4);                                                     /* summary: K4 back to the ride pages, no start */
    CHECK(ui_screen(u) == UI_SCR_RING && rec.state == REC_IDLE && !ui_take_rec_actions(u).start);
    fresh(REC_ACTIVE);
    tap(UI_K1);                                                     /* menu 结束骑行: pause and save */
    tap(UI_K2);                                                     /* last item: 结束骑行 */
    tap(UI_K4);
    CHECK(rec.state == REC_SAVING && ui_take_rec_actions(u).save && ui_screen(u) == UI_SCR_END);
}

/* K5 with the proposed defaults: short = bell, double = map page, long = mark (ui.md §4). */
static void key5(void)
{
    fresh(REC_ACTIVE);
    memcpy(m.key5, ui_key5_default, sizeof m.key5);
    tap(UI_K5);
    CHECK_EQ(ui_take_key_action(u), 0);                             /* a double is assigned: the short waits */
    advance(300);
    CHECK_EQ(ui_take_key_action(u), openride_link_KeyAction_KEY_ACTION_BELL);
    CHECK(ui_screen(u) == UI_SCR_RING && ui_page(u) == 0);
    ui_key(u, UI_K5, true, vt); advance(100); ui_key(u, UI_K5, false, vt); advance(100);
    ui_key(u, UI_K5, true, vt); advance(100); ui_key(u, UI_K5, false, vt); advance(400);
    CHECK_EQ(ui_page(u), m.layout.n_pages);                         /* double: map page, no bell */
    CHECK_EQ(ui_take_key_action(u), 0);
    press(UI_K5, 900);
    CHECK_EQ(ui_take_key_action(u), openride_link_KeyAction_KEY_ACTION_MARK);   /* long: mark, once */
    advance(500);
    CHECK_EQ(ui_take_key_action(u), 0);
    /* lap on K5 keeps the K4-long guard: only while recording */
    m.key5[0] = openride_link_KeyAction_KEY_ACTION_LAP; m.key5[1] = openride_link_KeyAction_KEY_ACTION_NONE;
    tap(UI_K5);
    CHECK(ui_take_rec_actions(u).lap);
    fresh(REC_PAUSED);
    m.key5[0] = openride_link_KeyAction_KEY_ACTION_LAP;
    tap(UI_K5);
    CHECK(!ui_take_rec_actions(u).lap);
    /* no action in menus, on cards, and the key that wakes the screen does nothing */
    m.key5[0] = openride_link_KeyAction_KEY_ACTION_BACKLIGHT;
    tap(UI_K1);
    CHECK(ui_screen(u) == UI_SCR_MENU);
    bool bl = m.backlight;
    tap(UI_K5);
    CHECK(m.backlight == bl);
    tap(UI_K1);
    m.battery_pct = 9;
    advance(100);
    tap(UI_K5);
    CHECK(m.backlight == bl);                                       /* 10 % card on top */
    fresh(REC_IDLE);
    m.key5[0] = openride_link_KeyAction_KEY_ACTION_BACKLIGHT;
    advance(5 * 60000 + 100);
    CHECK(m.screen_off);
    bl = m.backlight;
    tap(UI_K5);
    CHECK(!m.screen_off && m.backlight == bl);
    tap(UI_K5);
    advance(300);
    CHECK(m.backlight != bl);                                       /* backlight toggles */
}

static void laps_and_power(void)
{
    fresh(REC_ACTIVE);
    press(UI_K4, 900);
    rec_actions_t a = ui_take_rec_actions(u);
    CHECK(a.lap && rec.state == REC_ACTIVE);                        /* long K4 laps, does not pause */
    fresh(REC_PAUSED);
    tap(UI_K2);                                                     /* look at the data while paused */
    CHECK(ui_screen(u) == UI_SCR_RING);
    press(UI_K4, 900);
    CHECK(!ui_take_rec_actions(u).lap);
    fresh(REC_ACTIVE);
    press(UI_K1, 1500);
    CHECK(ui_screen(u) == UI_SCR_RING && rec.state == REC_ACTIVE);  /* between 0.8 and 3 s: nothing */
    press(UI_K1, 3100);
    a = ui_take_rec_actions(u);
    CHECK(a.save && !a.power_off && rec.state == REC_SAVING);       /* save first, then power off */
}

static void pages(void)
{
    fresh(REC_IDLE);
    int n = ui_ring_len(u);
    CHECK_EQ(n, 3 + 1 + 1 + 1);                                     /* 3 data pages, map, climb, laps */
    tap(UI_K2);
    CHECK_EQ(ui_page(u), n - 1);
    tap(UI_K3);
    CHECK_EQ(ui_page(u), 0);
    tap(UI_K2); tap(UI_K2);
    m.climb_count = 0;                                              /* climb page leaves the ring */
    m.layout.n_pages = 1;
    ui_refresh(u);
    CHECK(ui_page(u) < ui_ring_len(u));
}

static void cards(void)
{
    fresh(REC_ACTIVE);
    m.battery_pct = 9;
    advance(100);
    tap(UI_K1);                                                     /* 知道了 */
    CHECK(ui_screen(u) == UI_SCR_RING);
    tap(UI_K1);                                                     /* card gone: K1 opens the menu */
    CHECK(ui_screen(u) == UI_SCR_MENU);
    tap(UI_K1);
    m.battery_pct = 3;
    advance(100);
    tap(UI_K1);
    CHECK(ui_screen(u) == UI_SCR_RING);                             /* the 3 % card swallows K1 */
    advance(30000);
    rec_actions_t a = ui_take_rec_actions(u);
    CHECK(a.save && rec.state == REC_SAVING);                       /* countdown: save and power off */
    fresh(REC_ACTIVE);
    m.battery_pct = 3;
    advance(1000);
    m.charge = UI_CHG_CHARGING;                                     /* plugged in: countdown cancelled */
    advance(31000);
    CHECK(rec.state == REC_ACTIVE);
    fresh(REC_ACTIVE);
    ui_plugin_alert(u, 1, UI_ALERT_URGENT, "a", "b", 0, vt);
    ui_plugin_alert(u, 1, UI_ALERT_URGENT, "a", "c", 0, vt);        /* same id: replaced, not queued twice */
    tap(UI_K1);
    tap(UI_K1);
    CHECK(ui_screen(u) == UI_SCR_MENU);
}

/* Is a label with exactly this text on screen? */
static bool shown_in(lv_obj_t *o, const char *text)
{
    if (lv_obj_check_type(o, &lv_label_class) && !strcmp(lv_label_get_text(o), text)) return true;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) if (shown_in(lv_obj_get_child(o, i), text)) return true;
    return false;
}
static bool shown(const char *text) { lv_obj_update_layout(lv_screen_active()); return shown_in(lv_screen_active(), text); }

/* A banner's 5 s run from when it is first on screen, not from when it was queued (ui.md §11). */
static void banner_queue(void)
{
    fresh(REC_ACTIVE);
    m.nav = UI_NAV_ACTIVE; m.turn_type = UI_TURN_RIGHT; m.turn_dist_m = 300;   /* turn banner beats device banners */
    ui_banner(u, 1, "第 2 圈", vt);
    advance(6000);
    CHECK(!shown("第 2 圈"));
    m.turn_dist_m = NAN;
    ui_refresh(u);
    CHECK(shown("第 2 圈"));
    CHECK(shown("5 秒后收起"));
    advance(4500);
    CHECK(shown("第 2 圈"));
    advance(600);
    CHECK(!shown("第 2 圈"));
    m.turn_dist_m = 300;                                            /* 20 % battery is a safety banner: over the turn */
    m.battery_pct = 18;
    advance(100);
    CHECK(shown("电量 18%，注意充电"));
}

/* One off-route card per episode: closed once, it stays closed through reroute retries (ui.md §8). */
static void offroute_card(void)
{
    fresh(REC_ACTIVE);
    m.nav = UI_NAV_OFF_ROUTE;
    ui_refresh(u);
    CHECK(shown("已偏航") && shown("等待重算"));
    m.nav = UI_NAV_REROUTING;
    ui_refresh(u);
    CHECK(shown("已偏航") && shown("手机重算中…"));                 /* same card, second line changes */
    m.nav = UI_NAV_REROUTE_FAILED;
    ui_refresh(u);
    tap(UI_K1);
    CHECK(!shown("已偏航") && ui_screen(u) == UI_SCR_RING);
    m.nav = UI_NAV_REROUTING;                                       /* the phone retries: banner only */
    ui_refresh(u);
    CHECK(!shown("已偏航") && shown("手机重算中…"));
    m.nav = UI_NAV_ACTIVE;
    ui_refresh(u);
    m.nav = UI_NAV_OFF_ROUTE;                                       /* a new episode pops it again */
    ui_refresh(u);
    CHECK(shown("已偏航"));
}

/* Q7: with a broken data disk the bike computer rides without recording; a ride stopped by the disk gets a
 * card that outranks the turn card and goes away with K1 or when the disk is fine again (ui.md §3.2). */
static void storage(void)
{
    fresh(REC_IDLE);
    m.storage = UI_STO_FAULT;
    ui_refresh(u);
    CHECK(shown("存储故障"));                                       /* status bar, all the time */
    tap(UI_K4);
    CHECK(rec.state == REC_IDLE && !ui_take_rec_actions(u).start && shown("存储故障，不能记录"));
    m.storage = UI_STO_OK;
    tap(UI_K4);
    CHECK(rec.state == REC_ACTIVE);
    m.nav = UI_NAV_ACTIVE; m.turn_type = UI_TURN_RIGHT; m.turn_dist_m = 80;
    m.storage = UI_STO_FULL;
    rec_actions_t a;
    rec_step(&rec, REC_EV_STORAGE_FAIL, &a);
    CHECK(a.stopped);
    ui_storage_stopped(u, vt);
    CHECK(rec.state == REC_IDLE && shown("记录已停止，已写入的部分已保留") && shown("存储已满"));
    tap(UI_K1);
    CHECK(!shown("记录已停止，已写入的部分已保留") && shown("右转"));   /* closed: the turn card underneath */
    ui_storage_stopped(u, vt);
    m.storage = UI_STO_OK;
    ui_refresh(u);
    CHECK(!shown("记录已停止，已写入的部分已保留"));                   /* condition gone */
}

/* Screen sleep (ui.md §3.2, Q15): 5 min without keys while not recording; the waking key does nothing;
 * cards wake, banners do not; 30 more minutes off and not recording powers off. */
static void sleep_rules(void)
{
    fresh(REC_IDLE);
    advance(5 * 60000 - 1000);
    CHECK(!m.screen_off);
    advance(2000);
    CHECK(m.screen_off);
    tap(UI_K4);
    CHECK(!m.screen_off && rec.state == REC_IDLE && !ui_take_rec_actions(u).start);
    tap(UI_K4);
    CHECK(rec.state == REC_ACTIVE);
    advance(6 * 60000);
    CHECK(!m.screen_off);                                           /* never while recording */
    fresh(REC_PAUSED);
    advance(5 * 60000 + 100);
    CHECK(m.screen_off);
    ui_banner(u, 1, "第 2 圈", vt);
    CHECK(m.screen_off);
    m.battery_pct = 9;
    advance(100);
    CHECK(!m.screen_off && shown("电量 9%"));
    advance(40 * 60000);
    CHECK(m.screen_off && rec.state == REC_PAUSED && !ui_take_rec_actions(u).power_off);   /* paused: no auto power off */
    ui_wake(u, vt);                                                 /* the IMU saw movement */
    CHECK(!m.screen_off);
    fresh(REC_AUTO_PAUSED);
    advance(5 * 60000 + 100);
    rec_actions_t a;
    rec_step(&rec, REC_EV_MOVING, &a);                              /* rolling again: recording, screen on */
    advance(100);
    CHECK(!m.screen_off && rec.state == REC_ACTIVE);
    fresh(REC_IDLE);
    advance(35 * 60000 - 1000);
    CHECK(!ui_take_rec_actions(u).power_off);
    advance(2000);
    CHECK(ui_take_rec_actions(u).power_off);
}

/* Phone, sensor and arrival banners come from model changes; one gone before it was shown is dropped. */
static void model_banners(void)
{
    fresh(REC_ACTIVE);
    m.phone = UI_PHONE_DISCONNECTED;
    ui_refresh(u);
    CHECK(shown("手机已断开"));
    advance(6000);
    m.phone = UI_PHONE_CONNECTED;
    ui_refresh(u);
    CHECK(shown("手机已连接"));
    advance(6000);
    m.nav = UI_NAV_ACTIVE; m.turn_type = UI_TURN_RIGHT; m.turn_dist_m = 300;   /* the turn banner holds the top */
    m.phone = UI_PHONE_DISCONNECTED;
    ui_refresh(u);
    m.phone = UI_PHONE_CONNECTED;
    ui_refresh(u);
    m.turn_dist_m = NAN;
    ui_refresh(u);
    CHECK(!shown("手机已断开") && !shown("手机已连接"));
    CHECK(shown("152"));                                            /* page 1 heart rate */
    m.sens[UI_SENS_HR] = UI_SENS_DISCONNECTED;
    ui_refresh(u);
    CHECK(shown("心率带已断开") && !shown("152"));                  /* lost sensor: "--", whatever val holds */
    advance(6000);
    m.sens[UI_SENS_HR] = UI_SENS_UNPAIRED;
    ui_refresh(u);
    CHECK(!shown("152") && !shown("心率带已断开"));
    m.nav = UI_NAV_ARRIVED;
    ui_refresh(u);
    CHECK(shown("已到达终点"));
}

/* Phone gone on the map page: the badge says 沿用底图 and zooming says why no new map comes (ui.md §3.2). */
static void map_disconnected(void)
{
    fresh(REC_ACTIVE);
    while (ui_page(u) != m.layout.n_pages) tap(UI_K3);
    CHECK(shown("高德"));
    m.phone = UI_PHONE_DISCONNECTED;
    ui_refresh(u);
    advance(6000);
    CHECK(shown("沿用底图"));
    float mpp = m.map_m_per_px;
    press(UI_K2, 900);
    CHECK(m.map_m_per_px == mpp / 2 && shown("手机未连接，不能缩放底图"));
}

/* A label with this text lies wholly on the screen. */
static bool on_screen_in(lv_obj_t *o, const char *text)
{
    if (lv_obj_check_type(o, &lv_label_class) && !strcmp(lv_label_get_text(o), text)) {
        lv_area_t a;
        lv_obj_get_coords(o, &a);
        return a.y1 >= 0 && a.x1 >= 0 && a.y2 < lv_display_get_vertical_resolution(NULL) &&
               a.x2 < lv_display_get_horizontal_resolution(NULL);
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) if (on_screen_in(lv_obj_get_child(o, i), text)) return true;
    return false;
}
static bool on_screen(const char *text) { lv_obj_update_layout(lv_screen_active()); return on_screen_in(lv_screen_active(), text); }

/* The label with exactly this text, or NULL. */
static lv_obj_t *label_in(lv_obj_t *o, const char *text)
{
    if (lv_obj_check_type(o, &lv_label_class) && !strcmp(lv_label_get_text(o), text)) return o;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) {
        lv_obj_t *l = label_in(lv_obj_get_child(o, i), text);
        if (l) return l;
    }
    return NULL;
}

/* Top of `below` lies under the bottom of `above`, both on screen. */
static bool stacked(const char *above, const char *below)
{
    lv_obj_update_layout(lv_screen_active());
    lv_obj_t *a = label_in(lv_screen_active(), above), *b = label_in(lv_screen_active(), below);
    if (!a || !b) return false;
    lv_area_t ra, rb;
    lv_obj_get_coords(a, &ra);
    lv_obj_get_coords(b, &rb);
    return rb.y1 > ra.y2 && on_screen(below);
}

/* On the map page the turn card and the off-route card are bands at the top: the map's own marks (the source badge)
 * move below them instead of hiding under them, and the near turn leaves the map and its cells in view; on a data
 * page the turn card still fills the screen (ui.md §7.1). */
static void map_bands(void)
{
    fresh(REC_ACTIVE);
    m.nav = UI_NAV_ACTIVE; m.turn_type = UI_TURN_RIGHT; m.turn_dist_m = 80;
    snprintf(m.next_road, sizeof m.next_road, "科苑路");
    char enter[80];
    snprintf(enter, sizeof enter, TX(ENTER_ROAD), m.next_road);
    ui_refresh(u);
    CHECK(shown(enter));                                            /* data page: the full card */
    m.turn_dist_m = NAN;                                            /* keys would close the card: page first */
    ui_refresh(u);
    while (ui_page(u) != m.layout.n_pages) tap(UI_K3);              /* map page */
    m.turn_dist_m = 80;
    ui_refresh(u);
    CHECK(!shown(enter) && stacked("右转 科苑路", TX(AMAP)));
    m.turn_dist_m = 300;
    ui_refresh(u);
    CHECK(stacked("右转 科苑路", TX(AMAP)));                         /* the far turn banner */
    m.nav = UI_NAV_OFF_ROUTE; m.turn_dist_m = NAN;
    ui_refresh(u);
    CHECK(stacked(TX(WAIT_REROUTE), TX(AMAP)));
}

static bool solid_map(void *ctx, ui_pt_t center, float mpp, float up, hal_img_t *canvas)
{
    for (int y = 0; y < canvas->h; ++y)
        for (int x = 0; x < canvas->w; ++x) canvas->px[y * canvas->stride + x] = 0x1234;
    return true;
}

/* With a map covering the whole region, turning must not expose the background at the far corner. */
static void map_corners(void)
{
    fresh(REC_ACTIVE);
    m.map_src = UI_MAP_OSM_VECTOR;
    m.heading_up = true;
    m.heading_deg = 25;
    m.turn_dist_m = NAN;
    ui_set_map_vec(u, solid_map, NULL);
    ui_refresh(u);
    while (ui_page(u) != m.layout.n_pages) tap(UI_K3);
    CHECK_EQ(u->rot_img.px[0], 0x1234);
    CHECK_EQ(u->rot_img.px[u->rot_img.w - 1], 0x1234);
}

/* Top of the label with this text, in pixels; -1 when there is none. */
static int label_y(const char *text)
{
    lv_obj_update_layout(lv_screen_active());
    lv_obj_t *l = label_in(lv_screen_active(), text);
    lv_area_t a;
    if (!l) return -1;
    lv_obj_get_coords(l, &a);
    return a.y1;
}

/* What an object covers: a box or label its coordinates, a line or triangle its points. */
static void covers(lv_obj_t *o, lv_area_t *a)
{
    if (!ui_shape_area(o, a)) lv_obj_get_coords(o, a);
}

/* No band at the top (banner or off-route card) overlaps what the page under it drew: the band is the last full-width
 * box from y = 24 (the page draws first, the overlay after, the status bar last), and everything drawn before it
 * lies below it. */
static bool band_clear(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_update_layout(scr);
    int n = (int)lv_obj_get_child_count(scr), band = -1, top = ui_px(24);
    lv_area_t a, b;
    for (int i = 0; i < n; i++) {
        covers(lv_obj_get_child(scr, i), &a);
        if (a.x1 == 0 && a.y1 == top && lv_area_get_width(&a) == lv_display_get_horizontal_resolution(NULL)) band = i;
    }
    if (band < 0) return false;
    covers(lv_obj_get_child(scr, band), &b);
    for (int i = 0; i < band; i++) {
        covers(lv_obj_get_child(scr, i), &a);
        if (a.y1 <= b.y2) return false;
    }
    return true;
}

/* Data (4, 8, 6 cells), climb and laps pages give the top band its own room, day and night, for every kind of band
 * (ui.md §11); the room stays for a moment after the band so one coming back does not relayout. */
static void bands_clear_pages(void)
{
    for (int night = 0; night < 2; night++)
        for (int kind = 0; kind < 4; kind++)
            for (int p = 0; p < 6; p++) {
                fresh(REC_ACTIVE);
                m.scheme = night ? UI_SCHEME_NIGHT : UI_SCHEME_DAY;
                for (int i = 0; i < p; i++) tap(UI_K3);
                if (p == m.layout.n_pages || p >= ui_ring_len(u)) continue;   /* the map page: map_bands */
                if (kind == 0) { m.nav = UI_NAV_ACTIVE; m.turn_type = UI_TURN_RIGHT; m.turn_dist_m = 300; }
                if (kind == 1) ui_plugin_alert(u, 7, UI_ALERT_INFO, "补给提醒", "45 分钟了，吃一条能量胶，再喝两口水，前面十公里没有补给点", 5, vt);
                if (kind == 2) ui_banner(u, 1, "第 2 圈", vt);
                if (kind == 3) m.nav = UI_NAV_OFF_ROUTE;
                ui_refresh(u);
                if (!band_clear()) printf("band over page %d, kind %d, night %d\n", p, kind, night);
                CHECK(band_clear());
            }
    fresh(REC_ACTIVE);
    int y0 = label_y("速度");
    m.nav = UI_NAV_ACTIVE; m.turn_type = UI_TURN_RIGHT; m.turn_dist_m = 300;
    ui_refresh(u);
    int y1 = label_y("速度");
    CHECK(band_clear() && y1 > y0);
    m.turn_dist_m = 520;                                            /* out for a moment: the cells stay put */
    advance(1000); ui_refresh(u);
    CHECK(label_y("速度") == y1);
    m.turn_dist_m = 480;
    ui_refresh(u);
    CHECK(band_clear() && label_y("速度") == y1);
    m.turn_dist_m = 520;                                            /* out for good: the page gets the room back */
    advance(2500); ui_refresh(u);
    CHECK(label_y("速度") == y0);
}

/* Side bar (ui.md §7): navigating it shows the route; a car behind takes it at once and keeps it 3 s after the
 * last one; not navigating, the time in zones; a radar with nothing else to show, its own bar. */
static void side_bar(void)
{
    fresh(REC_ACTIVE);
    m.nav = UI_NAV_ACTIVE;
    m.radar_on = true;
    ui_refresh(u);
    CHECK_EQ(u->side, SIDE_ROUTE);                                  /* radar on, no car: the route */
    m.radar = 1; m.radar_n = 1; m.radar_cars[0] = (ui_radar_car_t){ 1, 0, 80 };
    ui_refresh(u);
    CHECK_EQ(u->side, SIDE_RADAR);
    m.radar = 0; m.radar_n = 0;
    advance(1000); ui_refresh(u);
    CHECK_EQ(u->side, SIDE_RADAR);                                  /* just gone: held */
    advance(2500); ui_refresh(u);
    CHECK_EQ(u->side, SIDE_ROUTE);
    m.nav = UI_NAV_NONE;
    ui_refresh(u);
    CHECK_EQ(u->side, SIDE_ZONES);
    memset(m.zone_s, 0, sizeof m.zone_s);
    ui_refresh(u);
    CHECK_EQ(u->side, SIDE_RADAR);
    m.radar_on = false;
    ui_refresh(u);
    CHECK_EQ(u->side, SIDE_NONE);
}

/* The longest quick menu (map page, navigating, recording: 7 items) and the settings list: every item can be reached
 * and is on the screen when selected; on 240x320 the list scrolls (ui.md §10). */
static void lists_fit(void)
{
    fresh(REC_IDLE);
    tap(UI_K4);                                                    /* recording */
    m.nav = UI_NAV_ACTIVE; m.turn_dist_m = NAN;
    while (ui_page(u) != m.layout.n_pages) tap(UI_K3);              /* map page */
    tap(UI_K1);
    CHECK_EQ(ui_screen(u), UI_SCR_MENU);
    const char *items[] = { TX(SET_SCHEME), TX(BACKLIGHT), TX(SENSORS), TX(SETTINGS), TX(TOGGLE_HEADING), TX(STOP_NAV), TX(END_RIDE) };
    for (int i = 0; i < 7; i++) {
        CHECK(on_screen(items[i]));
        tap(UI_K3);
    }
    CHECK(on_screen(TX(SET_SCHEME)));                              /* wrapped round to the top */
    tap(UI_K2);
    CHECK(on_screen(TX(END_RIDE)));
    tap(UI_K1);                                                    /* back to the ring */
    tap(UI_K1);                                                    /* menu again, then 设置 */
    for (int i = 0; i < 3; i++) tap(UI_K3);
    tap(UI_K4);
    CHECK_EQ(ui_screen(u), UI_SCR_SETTINGS);
    for (int i = 0; i < 6; i++) tap(UI_K3);
    CHECK(on_screen(TX(SET_SYSTEM)));
}

/* Boot self-test (R4): one banner per broken part, nothing for the parts that work. */
static void selftest_banners(void)
{
    fresh(REC_IDLE);
    ui_selftest(u, 1u << ST_BARO | 1u << ST_ANT, vt);
    CHECK(shown(TX(SELFTEST_BARO)));
    CHECK(!shown(TX(SELFTEST_IMU)) && !shown(TX(SELFTEST_GNSS)));
    advance(6000);
    CHECK(shown(TX(SELFTEST_ANT)));
    advance(6000);
    CHECK(!shown(TX(SELFTEST_ANT)) && !shown(TX(SELFTEST_BARO)));
    /* each says what is off and what replaces it, so none may end in "…": two lines of the 224 wide banner */
    const char *all[] = { TX(SELFTEST_IMU), TX(SELFTEST_BARO), TX(SELFTEST_GNSS), TX(SELFTEST_ANT) };
    for (int i = 0; i < 4; i++) {
        lv_point_t p;
        lv_text_get_size(&p, all[i], ui_f.cn16, 0, 0, ui_px(224), LV_TEXT_FLAG_NONE);
        CHECK(p.y <= 2 * ui_f.cn16->line_height);
    }
}

/* CTest runs the same behaviour checks on all panels. */
int main(int argc, char **argv)
{
    int w = 240, h = 320;
    if (argc == 3 && !strcmp(argv[1], "--size") && sscanf(argv[2], "%dx%d", &w, &h) != 2) return 2;
    lv_init();
    lv_tick_set_cb(vtick);
    lv_display_t *d = lv_display_create(w, h);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d, fb, NULL, (uint32_t)(w * h * 2), LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(d, flush);
    if (!sim_load_full_font(FONT_DIR, w)) return 1;
    ui_layout_for(w, h);                       /* glyphs() looks at the font set before the first ui_create */
    RUN(glyphs); RUN(layout); RUN(format); RUN(end_saves); RUN(key5); RUN(laps_and_power); RUN(pages); RUN(cards);
    RUN(banner_queue); RUN(offroute_card); RUN(storage); RUN(sleep_rules); RUN(model_banners); RUN(map_disconnected);
    RUN(lists_fit); RUN(selftest_banners); RUN(map_bands); RUN(map_corners); RUN(bands_clear_pages); RUN(side_bar);
    return DONE();
}
