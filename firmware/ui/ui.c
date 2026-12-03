/* Screens, keys and overlays (ui.md §3, §4, §10, §11). Every refresh rebuilds the screen from the model:
 * the UI holds no fact of its own besides navigation (screen, page, cursor) and overlay bookkeeping. */
#include <stdio.h>
#include <string.h>
#include "ui_internal.h"
#include "selftest.h"

#define C(hex) LV_COLOR_MAKE(((hex) >> 16) & 0xFF, ((hex) >> 8) & 0xFF, (hex) & 0xFF)
/* Day: direction C on A's base (white paper, near-black ink, orange only for the route); night: direction B (slate,
 * rounded blocks, orange readouts). docs/design/visual.md. */
static const lv_color_t theme_day[C_N] = {
    [C_BG] = C(0xFFFFFF), [C_FG] = C(0x141414), [C_FG2] = C(0x545A62), [C_LINE] = C(0xC9C4BB), [C_ACCENT] = C(0xFF8A00),
    [C_ON_ACCENT] = C(0x141414), [C_LINK] = C(0x1F5FD6), [C_OK] = C(0x1A7F37), [C_WARN] = C(0xFFD400),
    [C_WARN_TXT] = C(0x7A5F00), [C_ERR] = C(0xD0103A), [C_MAP_BG] = C(0xF3F0E6), [C_CARD] = C(0xFFFFFF), [C_NUM] = C(0x141414),
};
static const lv_color_t theme_night[C_N] = {
    [C_BG] = C(0x0E1114), [C_FG] = C(0xF2F4F6), [C_FG2] = C(0x8D97A1), [C_LINE] = C(0x2A323A), [C_ACCENT] = C(0xFF9A2E),
    [C_ON_ACCENT] = C(0x000000), [C_LINK] = C(0x5AA2FF), [C_OK] = C(0x3EDB5A), [C_WARN] = C(0xFFD84A),
    [C_WARN_TXT] = C(0xFFD84A), [C_ERR] = C(0xFF4D6A), [C_MAP_BG] = C(0x1E2228), [C_CARD] = C(0x1A2026), [C_NUM] = C(0xFF9A2E),
};
/* State colours, day cell fills and night chips alike (visual.md 2.3). Light enough for near-black digits (6.9~14.2:1);
 * none reads as the route orange: Z4 is a far lighter yellow, Z5 a red leaning to pink. */
const uint32_t ui_zone_rgb[8] = { 0, 0xD5D9DE, 0x74A8FF, 0x80D693, 0xFFE24D, 0xFF6F8A, 0xEB8AE6, 0xD2C2FF };

/* Proposals from ui.md §4 and §11. */
#define LONG_MS      800
#define POWER_MS     3000
#define REPEAT_MS    250
#define BANNER_MS    5000
#define LOW3_MS      30000
#define SLEEP_MS     (5 * 60000)    /* Q15: no key while idle or paused: screen off */
#define AUTO_OFF_MS  (30 * 60000)   /* Q15: then, not recording: power off */
/* Top overlays own a band under the status bar and the ring pages start below it (ui.md §7.1, §11): the turn banner,
 * the off-route card and the rerouting banner end at BAND_B; on the map page the turn card is a taller band. */
#define BAND_B       80
#define NEAR_B       (128 + UI_H - 320)
/* A band that comes back within this (the turn banner around 500 m, the next queued banner) finds the page already
 * laid out below it: no relayout, no numbers jumping twice. */
#define BAND_HOLD_MS 2000

/* Overlay ids: kind in the top byte, so the UI's own never collide with the owner's ui_banner ids. */
enum { CARD_OFFROUTE = 1, CARD_TURN, CARD_LOW10, CARD_LOW3, CARD_PLUGIN, CARD_DEVICE, OWN };
#define KEY(kind, sub) ((uint32_t)(kind) << 24 | ((sub) & 0xFFFFFF))
enum { ID_BATTERY20, ID_PHONE, ID_ARRIVED, ID_STORAGE, ID_NO_REC, ID_ZOOM, ID_CHANGE_IN_APP, ID_SENS,
       ID_SELFTEST = ID_SENS + UI_SENS_N };
#define OWN_ID(n) KEY(OWN, n)

bool ui_is_night(const ui_t *u) { return u->m->scheme == UI_SCHEME_NIGHT || (u->m->scheme == UI_SCHEME_AUTO && u->m->night_now); }

ui_t *ui_create(lv_display_t *disp, ui_model_t *m, rec_t *rec)
{
    static ui_t u;
    memset(&u, 0, sizeof u);
    u.disp = disp; u.m = m; u.rec = rec;
    u.rotate = hal_compose_rotate_scale;
    ui_layout_for(lv_display_get_horizontal_resolution(disp), lv_display_get_vertical_resolution(disp));
    int mw = ui_geo.w_px, mh = ui_geo.h_px - ui_px(24);       /* the map canvas, in pixels, under the status bar */
    u.map_buf = lv_draw_buf_create(mw, mh, LV_COLOR_FORMAT_RGB565, 0);
    u.map_img = (hal_img_t){ (uint16_t *)u.map_buf->data, mw, mh, u.map_buf->header.stride / 2 };
    int rw = mw + 2 * ui_px(ROT_MARGIN), rh = mh + 2 * ui_px(ROT_MARGIN);
    u.rot_buf = lv_draw_buf_create(rw, rh, LV_COLOR_FORMAT_RGB565, 0);
    u.rot_img = (hal_img_t){ (uint16_t *)u.rot_buf->data, rw, rh, u.rot_buf->header.stride / 2 };
    u.last_rec = rec->state;
    u.top_b = 24;
    return &u;
}

void ui_set_rotate(ui_t *u, ui_rotate_fn fn) { u->rotate = fn; }
void ui_map_settle(ui_t *u) { map_rot_reset(&u->rot); }
void ui_set_map_vec(ui_t *u, ui_map_vec_fn fn, void *ctx) { u->map_vec = fn; u->map_vec_ctx = ctx; }
ui_screen_t ui_screen(const ui_t *u) { return u->scr; }
int ui_page(const ui_t *u) { return u->page; }
static void follow_model(ui_t *u);

/* What changed during the boot screen raises no banner. */
void ui_boot_done(ui_t *u, uint32_t now) { follow_model(u); u->booted = true; u->scr = UI_SCR_RING; u->now = u->input_ms = now; }

void ui_wake(ui_t *u, uint32_t now)
{
    u->now = u->input_ms = now;
    if (u->m->screen_off) { u->m->screen_off = false; ui_refresh(u); }
}

/* ---- ring ---- */
typedef enum { PG_DATA, PG_MAP, PG_CLIMB, PG_LAPS } page_kind_t;

int ui_ring_len(const ui_t *u) { return u->m->layout.n_pages + 2 + (u->m->climb_count > 0); }

static page_kind_t page_kind(const ui_t *u, int p)
{
    int n = u->m->layout.n_pages;
    if (p < n) return PG_DATA;
    if (p == n) return PG_MAP;
    return (p == n + 1 && u->m->climb_count > 0) ? PG_CLIMB : PG_LAPS;
}

static void flip(ui_t *u, int d)
{
    int n = ui_ring_len(u);
    u->page = (u->page + d + n) % n;
}

/* ---- recording ---- */
static void rec_ev(ui_t *u, rec_event_t ev)
{
    rec_actions_t a;
    if (!rec_step(u->rec, ev, &a)) return;
    rec_actions_t *p = &u->pending;
    p->start |= a.start; p->lap |= a.lap; p->save |= a.save;
    p->stopped |= a.stopped; p->usb |= a.usb; p->power_off |= a.power_off;
}

rec_actions_t ui_take_rec_actions(ui_t *u)
{
    rec_actions_t a = u->pending;
    memset(&u->pending, 0, sizeof u->pending);
    return a;
}

static bool recording(rec_state_t s) { return s != REC_IDLE && s != REC_SAVING; }

/* The screen follows the recording state when it changes: pause page; ending from the pause page or the menu
 * saves, then shows the ride summary (ui.md §3). */
static void sync_screen(ui_t *u)
{
    rec_state_t s = u->rec->state, was = u->last_rec;
    u->last_rec = s;
    if (s == was || !u->booted) return;
    if ((s == REC_PAUSED || s == REC_AUTO_PAUSED) && (u->scr == UI_SCR_RING || u->scr == UI_SCR_END || u->scr == UI_SCR_MENU))
        u->scr = UI_SCR_PAUSE;
    else if (s == REC_ACTIVE && u->scr == UI_SCR_PAUSE) u->scr = UI_SCR_RING;
    else if (s == REC_SAVING && u->rec->then == REC_THEN_NONE && (u->scr == UI_SCR_PAUSE || u->scr == UI_SCR_MENU)) u->scr = UI_SCR_END;
    else if (s == REC_IDLE && u->scr == UI_SCR_PAUSE) u->scr = UI_SCR_RING;
}

/* ---- overlays ---- */
static bool dismissed(const ui_t *u, uint32_t key)
{
    for (int i = 0; i < u->n_dismissed; i++) if (u->dismissed[i] == key) return true;
    return false;
}

static void dismiss(ui_t *u, uint32_t key)
{
    if (!key || dismissed(u, key)) return;
    if (u->n_dismissed == UI_DISMISSED) memmove(u->dismissed, u->dismissed + 1, (UI_DISMISSED - 1) * sizeof(uint32_t)), u->n_dismissed--;
    u->dismissed[u->n_dismissed++] = key;
}

static void enqueue(ui_t *u, const ui_item_t *it)
{
    for (int i = 0; i < u->n_queue; i++)
        if (u->queue[i].id == it->id) { u->queue[i] = *it; return; }   /* same id: replace in place */
    if (u->n_queue == UI_QUEUE) {                                       /* full: drop the lowest */
        int lo = 0;
        for (int i = 1; i < u->n_queue; i++) if (u->queue[i].prio < u->queue[lo].prio) lo = i;
        if (u->queue[lo].prio > it->prio) return;
        u->queue[lo] = *it;
        return;
    }
    u->queue[u->n_queue++] = *it;
}

static void unqueue(ui_t *u, int i) { memmove(u->queue + i, u->queue + i + 1, (--u->n_queue - i) * sizeof *u->queue); }

static void post(ui_t *u, const ui_item_t *it, uint32_t now)
{
    u->now = now;
    enqueue(u, it);
    ui_refresh(u);
}

void ui_plugin_alert(ui_t *u, uint32_t id, ui_alert_level_t lv, const char *title, const char *text, uint32_t display_s, uint32_t now)
{
    ui_item_t it = { .id = KEY(CARD_PLUGIN, id), .prio = lv == UI_ALERT_WARNING ? PRIO_PLUGIN_WARNING : PRIO_PLUGIN_INFO,
                     .card = lv == UI_ALERT_URGENT, .plugin = true };
    snprintf(it.title, sizeof it.title, "%s", title);
    snprintf(it.text, sizeof it.text, "%s", text);
    if (!it.card) it.show_ms = (display_s ? display_s : 5) * 1000;
    post(u, &it, now);
}

void ui_plugin_alert_dismiss(ui_t *u, uint32_t id)
{
    for (int i = 0; i < u->n_queue; i++) if (u->queue[i].id == KEY(CARD_PLUGIN, id)) { unqueue(u, i); break; }
    ui_refresh(u);
}

static ui_item_t banner_item(uint32_t id, uint8_t prio, const char *text)
{
    ui_item_t it = { .id = id, .prio = prio, .show_ms = BANNER_MS };
    snprintf(it.text, sizeof it.text, "%s", text);
    return it;
}

static void banner(ui_t *u, uint32_t id, uint8_t prio, const char *text, uint32_t now)
{
    ui_item_t it = banner_item(id, prio, text);
    post(u, &it, now);
}

void ui_banner(ui_t *u, uint32_t id, const char *text, uint32_t now) { banner(u, id, PRIO_DEVICE, text, now); }

void ui_power_off(ui_t *u, uint32_t now)
{
    u->now = now;
    rec_ev(u, REC_EV_POWER_OFF);
    ui_refresh(u);
}

void ui_selftest(ui_t *u, uint8_t broken, uint32_t now)
{
    static const ui_text_id_t t[] = { [ST_IMU] = TX_SELFTEST_IMU, [ST_BARO] = TX_SELFTEST_BARO, [ST_GNSS] = TX_SELFTEST_GNSS,
                                      [ST_ANT] = TX_SELFTEST_ANT };
    for (int i = 0; i < ST_STORAGE; i++)
        if (broken >> i & 1) { ui_item_t it = banner_item(OWN_ID(ID_SELFTEST + i), PRIO_DEVICE, ui_text[t[i]]); enqueue(u, &it); }
    u->now = now;
    ui_refresh(u);
}

static bool sto_bad(const ui_model_t *m) { return m->storage == UI_STO_FAULT || m->storage == UI_STO_FULL; }
static const char *sto_name(const ui_model_t *m) { return m->storage == UI_STO_FULL ? TX(STORAGE_FULL) : TX(STORAGE_FAULT); }

void ui_storage_stopped(ui_t *u, uint32_t now)
{
    ui_item_t it = { .id = OWN_ID(ID_STORAGE), .prio = PRIO_SAFETY, .card = true };
    snprintf(it.title, sizeof it.title, "%s", sto_name(u->m));
    snprintf(it.text, sizeof it.text, "%s", TX(REC_STOPPED));
    post(u, &it, now);
}

/* Drop a queued item; one already on screen only when `shown_too`. True if something was dropped. */
static bool drop(ui_t *u, uint32_t id, bool shown_too)
{
    for (int i = 0; i < u->n_queue; i++)
        if (u->queue[i].id == id && (shown_too || !u->queue[i].until_ms)) { unqueue(u, i); return true; }
    return false;
}

/* Queued without a refresh: follow_model runs inside one. */
static void note(ui_t *u, uint32_t id, uint8_t prio, const char *text)
{
    ui_item_t it = banner_item(id, prio, text);
    enqueue(u, &it);
}

/* Banners that project model changes (ui.md §3.2 手机断开, §8 到达, §11), raised here so every owner gets
 * them the same way. One whose condition went away before it was shown is dropped (§11). */
static void follow_model(ui_t *u)
{
    ui_model_t *m = u->m;
    static const ui_text_id_t lost[UI_SENS_N] = { TX_HR_LOST, TX_POWER_LOST, TX_SPEED_LOST, TX_CADENCE_LOST };
    if (u->booted) {
        if (m->phone == UI_PHONE_DISCONNECTED && u->last_phone == UI_PHONE_CONNECTED)
            note(u, OWN_ID(ID_PHONE), PRIO_DEVICE, TX(PHONE_DISCONNECTED));
        else if (m->phone == UI_PHONE_CONNECTED && u->last_phone == UI_PHONE_DISCONNECTED && !drop(u, OWN_ID(ID_PHONE), false))
            note(u, OWN_ID(ID_PHONE), PRIO_DEVICE, TX(PHONE_CONNECTED));
        for (int k = 0; k < UI_SENS_N; k++) {
            bool on = m->sens[k] == UI_SENS_CONNECTED, was = u->last_sens[k] == UI_SENS_CONNECTED;
            if (was && !on && m->sens[k] != UI_SENS_UNPAIRED) note(u, OWN_ID(ID_SENS + k), PRIO_DEVICE, ui_text[lost[k]]);
            if (on && !was) drop(u, OWN_ID(ID_SENS + k), false);
        }
        if (m->nav == UI_NAV_ARRIVED && u->last_nav != UI_NAV_ARRIVED) note(u, OWN_ID(ID_ARRIVED), PRIO_TURN, TX(ARRIVED));
        if (!sto_bad(m)) drop(u, OWN_ID(ID_STORAGE), true);
    }
    u->last_phone = m->phone;
    memcpy(u->last_sens, m->sens, sizeof u->last_sens);
    u->last_nav = m->nav;
}

typedef struct { uint32_t key; int kind; const ui_item_t *item; } card_t;

/* The highest queued card of at least `lo` priority; the earlier one on a tie. */
static card_t queued_card(ui_t *u, int lo)
{
    const ui_item_t *best = NULL;
    for (int i = 0; i < u->n_queue; i++)
        if (u->queue[i].card && u->queue[i].prio >= lo && (!best || u->queue[i].prio > best->prio)) best = &u->queue[i];
    return best ? (card_t){ best->id, best->plugin ? CARD_PLUGIN : CARD_DEVICE, best } : (card_t){ 0 };
}

/* The card on screen: model cards computed each time, queued cards (storage, plugin URGENT) by priority (ui.md §11). */
static card_t top_card(ui_t *u)
{
    ui_model_t *m = u->m;
    card_t c = { 0 };
    uint32_t want[4];
    int nw = 0;
    if (m->battery_pct <= 3 && m->charge == UI_CHG_DISCHARGING) want[nw++] = KEY(CARD_LOW3, 0);
    else if (m->battery_pct <= 10 && m->charge == UI_CHG_DISCHARGING) want[nw++] = KEY(CARD_LOW10, 0);
    /* one off-route card whatever the nav state inside the episode: once closed it stays closed until
     * back on route (ui.md §8: a failed reroute closed with K1 does not pop up again when retrying) */
    if (ui_off_route(m)) want[nw++] = KEY(CARD_OFFROUTE, 0);
    int safety = nw;
    if (ui_turn_within(m, UI_TURN_CARD_M)) want[nw++] = KEY(CARD_TURN, 0);
    /* a dismissal lasts while its condition holds */
    for (int i = 0; i < u->n_dismissed;) {
        bool still = (u->dismissed[i] >> 24) == CARD_PLUGIN;
        for (int j = 0; j < nw; j++) still |= want[j] == u->dismissed[i];
        if (still) i++; else memmove(u->dismissed + i, u->dismissed + i + 1, (--u->n_dismissed - i) * sizeof(uint32_t));
    }
    /* battery and off-route, queued safety cards (storage), the turn card, other queued cards */
    for (int j = 0; j < nw; j++) {
        if (j == safety && (c = queued_card(u, PRIO_SAFETY)).key) return c;
        if (!dismissed(u, want[j])) { c.key = want[j]; c.kind = want[j] >> 24; return c; }
    }
    return queued_card(u, 0);
}

/* ---- keys ---- */
static void card_key(ui_t *u, card_t c, ui_key_t k)
{
    if (c.kind == CARD_LOW3) { if (k == UI_K4) rec_ev(u, REC_EV_POWER_OFF); return; }   /* cannot be closed */
    if (k == UI_K4) {                                                                     /* constructive action, if any */
        if (c.kind == CARD_LOW10 && u->m->backlight) { u->m->backlight = false; dismiss(u, c.key); }
        return;
    }
    if (c.item) drop(u, c.key, true); else dismiss(u, c.key);
    if (k == UI_K2 && u->scr == UI_SCR_RING) flip(u, -1);
    if (k == UI_K3 && u->scr == UI_SCR_RING) flip(u, 1);
}

typedef enum { MI_SCHEME, MI_BACKLIGHT, MI_SENSORS, MI_SETTINGS, MI_HEADING, MI_STOP_NAV, MI_END_RIDE } menu_item_t;

static int menu_items(const ui_t *u, menu_item_t *out)
{
    int n = 0;
    out[n++] = MI_SCHEME; out[n++] = MI_BACKLIGHT; out[n++] = MI_SENSORS; out[n++] = MI_SETTINGS;
    if (u->menu_from == UI_SCR_RING && page_kind(u, u->page) == PG_MAP) out[n++] = MI_HEADING;
    if (u->m->nav != UI_NAV_NONE) out[n++] = MI_STOP_NAV;
    if (recording(u->rec->state)) out[n++] = MI_END_RIDE;
    return n;
}

#define SETTINGS_N 7
#define SENSORS_N 6

/* List rows of 40 units from y = 58 (row()): 6 fit on 240x320, 7 on 320x480. */
static int rows_visible(void) { return (UI_H - 58) / 40; }

static void list_move(ui_t *u, int d, int n)
{
    u->cursor = (u->cursor + d + n) % n;
    if (u->cursor < u->scroll) u->scroll = u->cursor;
    if (u->cursor >= u->scroll + rows_visible()) u->scroll = u->cursor - rows_visible() + 1;
}

bool ui_take_stop_nav(ui_t *u) { bool r = u->stop_nav; u->stop_nav = false; return r; }

static void short_key(ui_t *u, ui_key_t k)
{
    ui_model_t *m = u->m;
    switch (u->scr) {
    case UI_SCR_BOOT: return;
    case UI_SCR_RING:
        if (k == UI_K1) { u->menu_from = UI_SCR_RING; u->scr = UI_SCR_MENU; u->cursor = u->scroll = 0; }
        else if (k == UI_K2) flip(u, -1);
        else if (k == UI_K3) flip(u, 1);
        else if (u->rec->state == REC_IDLE && sto_bad(m)) {      /* Q7: ride without recording */
            char b[64];
            snprintf(b, sizeof b, TX(CANNOT_RECORD), sto_name(m));
            banner(u, OWN_ID(ID_NO_REC), PRIO_SAFETY, b, u->now);
        } else rec_ev(u, REC_EV_K4_SHORT);
        return;
    case UI_SCR_PAUSE:
        if (k == UI_K1) { u->menu_from = UI_SCR_PAUSE; u->scr = UI_SCR_MENU; u->cursor = u->scroll = 0; }
        else if (k == UI_K2) { u->scr = UI_SCR_RING; flip(u, -1); }
        else if (k == UI_K3) {
            if (u->rec->state == REC_PAUSED) rec_ev(u, REC_EV_END);
            else { u->scr = UI_SCR_RING; flip(u, 1); }               /* auto pause: no end from here */
        } else rec_ev(u, REC_EV_K4_SHORT);
        return;
    case UI_SCR_END:                                                  /* read-only summary */
        if (k == UI_K1 || k == UI_K4) u->scr = UI_SCR_RING;
        return;
    case UI_SCR_MENU: {
        menu_item_t it[8];
        int n = menu_items(u, it);
        if (k == UI_K1) { u->scr = u->menu_from; return; }
        if (k != UI_K4) { list_move(u, k == UI_K2 ? -1 : 1, n); return; }
        switch (it[u->cursor]) {
        case MI_SCHEME: m->scheme = (m->scheme + 1) % 3; break;
        case MI_BACKLIGHT: m->backlight = !m->backlight; break;
        case MI_SENSORS: u->scr = UI_SCR_SENSORS; u->cursor = u->scroll = 0; break;
        case MI_SETTINGS: u->scr = UI_SCR_SETTINGS; u->cursor = 0; u->scroll = 0; break;
        case MI_HEADING: m->heading_up = !m->heading_up; u->scr = u->menu_from; break;
        case MI_STOP_NAV: u->stop_nav = true; u->scr = u->menu_from; break;
        case MI_END_RIDE:                                             /* pause, then end: saved at once */
            if (u->rec->state != REC_PAUSED) rec_ev(u, REC_EV_K4_SHORT);
            rec_ev(u, REC_EV_END);
            break;
        }
        return;
    }
    case UI_SCR_SETTINGS:
        if (k == UI_K1) { u->scr = UI_SCR_MENU; u->cursor = u->scroll = 0; return; }
        if (k == UI_K4) {                                             /* complex settings live in the App (ui.md §10) */
            if (u->cursor == 2) m->scheme = (m->scheme + 1) % 3; else banner(u, OWN_ID(ID_CHANGE_IN_APP), PRIO_DEVICE, TX(CHANGE_IN_APP), u->now);
            return;
        }
        list_move(u, k == UI_K2 ? -1 : 1, SETTINGS_N);
        return;
    case UI_SCR_SENSORS:
        if (k == UI_K1) { u->scr = UI_SCR_MENU; u->cursor = u->scroll = 0; return; }
        if (k != UI_K4) list_move(u, k == UI_K2 ? -1 : 1, SENSORS_N);
        return;
    }
}

static bool exclusive(const ui_t *u) { return u->m->storage == UI_STO_USB || u->rec->state == REC_SAVING; }

static void long_key(ui_t *u, ui_key_t k)
{
    if (k == UI_K4 && (u->scr == UI_SCR_RING || u->scr == UI_SCR_PAUSE)) { rec_ev(u, REC_EV_K4_LONG); return; }
    bool map = u->scr == UI_SCR_RING && page_kind(u, u->page) == PG_MAP;
    if (map && (k == UI_K2 || k == UI_K3)) {   /* one zoom level per hold; 10 s without keys goes back to auto (owner) */
        u->m->map_m_per_px *= k == UI_K2 ? 0.5f : 2.0f;
        /* no phone, no new raster: zoom inside the frame on screen and say so (ui.md §3.2) */
        if (ui_map_src(u->m) == UI_MAP_KEPT) banner(u, OWN_ID(ID_ZOOM), PRIO_DEVICE, TX(NO_ZOOM), u->now);
        return;
    }
    if ((k == UI_K2 || k == UI_K3) && (u->scr == UI_SCR_MENU || u->scr == UI_SCR_SETTINGS || u->scr == UI_SCR_SENSORS))
        short_key(u, k), u->repeat_ms[k] = u->now;
}

/* K5 (ui.md §4): on the ride pages and the pause page only; lap keeps the K4-long guard (recording only). */
static void key5_action(ui_t *u, key5_press_t p)
{
    if (!p || exclusive(u) || (u->scr != UI_SCR_RING && u->scr != UI_SCR_PAUSE) || top_card(u).key) return;
    ui_model_t *m = u->m;
    switch (m->key5[p - 1]) {
    case openride_link_KeyAction_KEY_ACTION_LAP: rec_ev(u, REC_EV_K4_LONG); break;
    case openride_link_KeyAction_KEY_ACTION_MAP_PAGE: u->scr = UI_SCR_RING; u->page = m->layout.n_pages; break;
    case openride_link_KeyAction_KEY_ACTION_ZOOM:                                                     /* in, then back out */
        m->map_m_per_px = m->map_m_per_px <= 0.5f ? 4.0f : m->map_m_per_px * 0.5f;
        if (ui_map_src(m) == UI_MAP_KEPT) banner(u, OWN_ID(ID_ZOOM), PRIO_DEVICE, TX(NO_ZOOM), u->now);
        break;
    case openride_link_KeyAction_KEY_ACTION_BACKLIGHT: m->backlight = !m->backlight; break;
    case openride_link_KeyAction_KEY_ACTION_NONE: break;
    default: u->key_action = m->key5[p - 1]; break;                   /* mark, plugin, bell: the owner */
    }
}

const uint8_t ui_key5_default[3] = { openride_link_KeyAction_KEY_ACTION_BELL, openride_link_KeyAction_KEY_ACTION_MAP_PAGE, openride_link_KeyAction_KEY_ACTION_MARK };

int ui_take_key_action(ui_t *u) { int a = u->key_action; u->key_action = 0; return a; }

void ui_cue_in(const ui_t *u, cue_in_t *o)
{
    const ui_model_t *m = u->m;
    rec_state_t r = u->rec->state;
    float z = m->val[m->light_rule == CUE_RULE_HR ? UI_F_HR_ZONE : UI_F_POWER_ZONE];
    *o = (cue_in_t){
        .rec = (uint8_t)rec_link_state(r), .saving = r == REC_SAVING, .laps = m->n_laps,
        .nav = (uint8_t)m->nav, .turn_dist_m = m->turn_dist_m,
        .turn_side = m->turn_type == UI_TURN_LEFT ? 1 : m->turn_type == UI_TURN_RIGHT ? 2 : 0,
        .radar = m->radar, .rule = m->light_rule, .zone = isnan(z) ? 0 : (uint8_t)z, .shift = m->shift,
        .fix = m->loc != UI_LOC_SEARCH, .dr = m->loc == UI_LOC_DR, .night = ui_is_night(u),
        .battery_pct = m->battery_pct, .discharging = m->charge == UI_CHG_DISCHARGING,
    };
    for (int k = 0; k < UI_SENS_N; k++) {
        if (m->sens[k] != UI_SENS_UNPAIRED) o->sens_paired |= (uint8_t)(1u << k);
        if (m->sens[k] == UI_SENS_CONNECTED) o->sens_on |= (uint8_t)(1u << k);
    }
}

void ui_key(ui_t *u, ui_key_t k, bool down, uint32_t now)
{
    u->now = now;
    if (down && u->m->screen_off) { ui_wake(u, now); return; }      /* only wakes: its release finds no press */
    u->input_ms = now;
    if (k == UI_K5) {
        key5_action(u, key5_edge(&u->k5, down, now, u->m->key5[1] != 0));
        ui_refresh(u);
        return;
    }
    if (down) {
        if (u->down[k]) return;                                       /* auto-repeat from the host */
        u->down[k] = true; u->long_fired[k] = false; u->down_ms[k] = now;
        ui_refresh(u);
        return;
    }
    if (!u->down[k]) return;
    u->down[k] = false;
    if (exclusive(u) || u->long_fired[k] || now - u->down_ms[k] >= LONG_MS) { ui_refresh(u); return; }
    card_t c = u->scr == UI_SCR_BOOT ? (card_t){ 0 } : top_card(u);
    if (c.key) card_key(u, c, k); else short_key(u, k);
    ui_refresh(u);
}

void ui_tick(ui_t *u, uint32_t now)
{
    u->now = now;
    bool dirty = false;
    for (int k = 0; k < UI_KEYS; k++) {
        if (!u->down[k]) continue;
        uint32_t held = now - u->down_ms[k];
        if (k == UI_K1 && held >= POWER_MS && !u->long_fired[k] && !exclusive(u)) {
            u->long_fired[k] = true; rec_ev(u, REC_EV_POWER_OFF); dirty = true;
        } else if (k != UI_K1 && held >= LONG_MS && !u->long_fired[k] && !exclusive(u)) {
            u->long_fired[k] = true; long_key(u, k); dirty = true;
        } else if (u->long_fired[k] && u->repeat_ms[k] && now - u->repeat_ms[k] >= REPEAT_MS) {
            short_key(u, k); u->repeat_ms[k] = now; dirty = true;
        }
    }
    key5_press_t k5 = key5_tick(&u->k5, now);
    if (k5) { key5_action(u, k5); dirty = true; }
    for (int i = 0; i < u->n_queue; i++)
        if (u->queue[i].until_ms && (int32_t)(now - u->queue[i].until_ms) >= 0) { unqueue(u, i--); dirty = true; }
        else if (u->queue[i].until_ms && (u->queue[i].until_ms - now + 999) / 1000 != u->queue[i].left_s) dirty = true;
    /* 3 % countdown (ui.md §10): cancelled by charging, never by a key */
    ui_model_t *m = u->m;
    if (m->battery_pct <= 3 && m->charge == UI_CHG_DISCHARGING) {
        if (!u->low3_since) u->low3_since = now ? now : 1;
        else if (now - u->low3_since >= LOW3_MS && !u->low3_fired) { u->low3_fired = true; rec_ev(u, REC_EV_POWER_OFF); }
        dirty = true;
    } else u->low3_since = 0, u->low3_fired = false;
    if (m->battery_pct <= 20 && m->charge == UI_CHG_DISCHARGING && !u->warned20) {
        u->warned20 = true;
        char b[48];
        snprintf(b, sizeof b, TX(BATTERY_LOW_BANNER), m->battery_pct);
        banner(u, OWN_ID(ID_BATTERY20), PRIO_SAFETY, b, now);
    }
    if (m->battery_pct > 20) u->warned20 = false;
    for (int k = 0; k < UI_KEYS; k++) if (!u->down[k]) u->repeat_ms[k] = 0;
    /* screen sleep (ui.md §3.2, Q15): never while recording or in an exclusive mode */
    rec_state_t r = u->rec->state;
    bool riding = r == REC_ACTIVE || exclusive(u);
    if (m->screen_off && riding) { m->screen_off = false; u->input_ms = now; dirty = true; }
    else if (!m->screen_off && !riding && u->booted && now - u->input_ms >= SLEEP_MS) { m->screen_off = true; u->off_ms = now; dirty = true; }
    else if (m->screen_off && r == REC_IDLE && now - u->off_ms >= AUTO_OFF_MS) { u->off_ms = now; rec_ev(u, REC_EV_POWER_OFF); }
    if (dirty) ui_refresh(u);
}

/* ---- status bar (ui.md §5), direction B's layout: white in the day, slate at night ---- */
static lv_obj_t *dot(lv_obj_t *s, int x, int y, int d, lv_color_t c)
{
    lv_obj_t *o = ui_box(s, x, y, d, d, c);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    return o;
}

/* Location around (x, y). Each state differs in shape, not only colour: fixed = ring, ticks and a centre dot;
 * searching = ring and ticks without the dot, blinking (1 s on, 1 s off); dead reckoning = ticks and dot without the
 * ring; lost (dead reckoning past its limit) = red ring struck through. */
static void gps_icon(ui_t *u, lv_obj_t *s, int x, int y)
{
    const ui_model_t *m = u->m;
    bool search = m->loc == UI_LOC_SEARCH, dr = m->loc == UI_LOC_DR, lost = dr && m->dr_lost;
    if (search && (u->now / 1000) % 2) return;
    lv_color_t c = lost ? P(u, C_ERR) : P(u, C_FG);
    if (!dr || lost) lv_obj_set_style_radius(ui_frame(s, x - 6, y - 6, 13, 13, 2, c), LV_RADIUS_CIRCLE, 0);
    lv_point_precise_t t[4][2] = { { { x, y - 9 }, { x, y - 5 } }, { { x, y + 5 }, { x, y + 9 } },
                                   { { x - 9, y }, { x - 5, y } }, { { x + 5, y }, { x + 9, y } } };
    for (int i = 0; i < 4; i++) ui_line(s, t[i], 2, 2, c, false);
    if (lost) { lv_point_precise_t sl[] = { { x - 8, y + 8 }, { x + 8, y - 8 } }; ui_line(s, sl, 2, 2, c, false); }
    else if (!search) dot(s, x - 2, y - 2, 5, c);
    if (m->loc == UI_LOC_PHONE) ui_frame(s, x + 5, y, 6, 10, 1, c);
}

/* Heart on a 14x13 box at (x, y), red. Connected: solid. Not delivering (searching, disconnected): an outline
 * struck through. */
static void hr_icon(ui_t *u, lv_obj_t *s, int x, int y, bool ok)
{
    lv_color_t red = P(u, C_ERR), bg = P(u, C_BG);
    dot(s, x, y, 8, red); dot(s, x + 6, y, 8, red);
    ui_tri(s, x, y + 5, x + 14, y + 5, x + 7, y + 13, red);
    if (ok) return;
    dot(s, x + 2, y + 2, 4, bg); dot(s, x + 8, y + 2, 4, bg);
    ui_tri(s, x + 3, y + 5, x + 11, y + 5, x + 7, y + 10, bg);
    lv_point_precise_t sl[] = { { x - 1, y + 14 }, { x + 15, y - 1 } };
    ui_line(s, sl, 2, 2, red, false);
}

/* Ring position as pills (B), ending at `right`: the current page long, in the readout colour (ink by day, orange at night). */
static void page_pills(ui_t *u, lv_obj_t *s, int right)
{
    int n = ui_ring_len(u), step = n > 1 && 44 / (n - 1) < 7 ? 44 / (n - 1) : 7, gap = step >= 6 ? 3 : 2;
    int x = right - (n - 1) * step - 12;
    for (int i = 0; i < n; i++) {
        bool cur = i == u->page;
        int w = cur ? 12 : step - gap;
        lv_obj_set_style_radius(ui_box(s, x, 9, w, 4, cur ? P(u, C_NUM) : P(u, C_FG2)), ui_px(2), 0);
        x += w + gap;
    }
}

/* Battery at a fixed place and width, 199..239: the percentage inside an outline, the fill says the state. Normal:
 * outline only. 20 % or less on battery: red. Charging or full: green with a bolt. Charging paused by temperature:
 * yellow with "!". */
static void battery_icon(ui_t *u, lv_obj_t *s)
{
    ui_model_t *m = u->m;
    bool chg = m->charge == UI_CHG_CHARGING || m->charge == UI_CHG_FULL, hot = m->charge == UI_CHG_PAUSED_TEMP;
    bool low = !chg && !hot && m->battery_pct <= 20;
    ui_color_t st = chg ? C_OK : hot ? C_WARN : low ? C_ERR : C_FG;
    lv_color_t edge = P(u, st), ink = P(u, C_FG);
    lv_obj_t *body = ui_frame(s, 199, 4, 36, 16, 2, edge);
    lv_obj_set_style_radius(body, ui_px(3), 0);
    ui_box(s, 235, 9, 3, 6, edge);                                   /* the cap */
    if (st != C_FG) {
        lv_obj_set_style_bg_color(body, edge, 0);
        lv_obj_set_style_bg_opa(body, LV_OPA_COVER, 0);
        /* day fills are dark (white digits), night fills light (black digits) */
        ink = st == C_WARN || ui_is_night(u) ? lv_color_black() : lv_color_white();
    }
    char b[8];
    snprintf(b, sizeof b, "%d", m->battery_pct);
    const lv_font_t *f = m->battery_pct >= 100 ? ui_f.lat14 : ui_f.lat16;   /* "100" and a bolt fit inside */
    int w = ui_text_w(f, b), mark = chg || hot ? 7 : 0, x = 217 - (w + mark) / 2;
    ui_txt(s, f, ink, x + mark, 17, AL_L, 0, b);
    if (chg) { ui_tri(s, x + 4, 6, x, 12, x + 3, 12, ink); ui_tri(s, x + 2, 11, x + 5, 11, x + 1, 18, ink); }
    else if (hot) ui_txt(s, ui_f.lat16, ink, x + 2, 17, AL_C, 0, "!");
}

void ui_draw_status(ui_t *u, lv_obj_t *s)
{
    ui_model_t *m = u->m;
    lv_color_t fg = P(u, C_FG), red = P(u, C_ERR);
    char b[16];
    ui_box(s, 0, 0, UI_W, 24, P(u, C_BG));
    if (m->clock_min < 0) snprintf(b, sizeof b, "--:--");
    else snprintf(b, sizeof b, "%d:%02d", (int)(m->clock_min / 60 % 24), (int)(m->clock_min % 60));
    ui_txt(s, ui_f.lat16, fg, 4, 17, AL_L, 0, b);
    gps_icon(u, s, 56, 11);
    if (m->phone != UI_PHONE_UNPAIRED) {
        bool bad = m->phone == UI_PHONE_DISCONNECTED;
        lv_obj_t *ph = ui_frame(s, 74, 3, 9, 16, 2, bad ? red : fg);
        lv_obj_set_style_radius(ph, 2, 0);
        if (bad) { lv_point_precise_t sl[] = { { 72, 20 }, { 85, 2 } }; ui_line(s, sl, 2, 2, red, false); }
        if (m->phone == UI_PHONE_INCOMPATIBLE) ui_txt(s, ui_f.lat13, red, 86, 17, AL_L, 0, "!");
    }
    int x = 92;
    if (m->sens[UI_SENS_HR] != UI_SENS_UNPAIRED) { hr_icon(u, s, x, 5, m->sens[UI_SENS_HR] == UI_SENS_CONNECTED); x += 18; }
    if (m->sens[UI_SENS_POWER] != UI_SENS_UNPAIRED)
        ui_txt(s, ui_f.lat16, m->sens[UI_SENS_POWER] == UI_SENS_CONNECTED ? fg : red, x, 17, AL_L, 0, "W");
    if (sto_bad(m)) ui_txt(s, ui_f.cn14, red, 146, 17, AL_C, 64, sto_name(m));   /* Q7: stays while it lasts */
    else if (u->scr == UI_SCR_RING) page_pills(u, s, 176);
    rec_state_t r = u->rec->state;
    if (r == REC_ACTIVE) dot(s, 182, 6, 11, red);
    else if (r != REC_IDLE) { ui_box(s, 182, 5, 4, 13, fg); ui_box(s, 189, 5, 4, 13, fg); }
    battery_icon(u, s);
    if (!ui_is_night(u)) ui_box(s, 0, 23, UI_W, 1, P(u, C_LINE));
}

/* ---- simple screens ---- */
static lv_obj_t *title(ui_t *u, lv_obj_t *s, const char *t)
{
    ui_txt(s, ui_f.cn24, P(u, C_FG), 120, 48, AL_C, 220, t);
    return ui_box(s, 0, 56, UI_W, 2, P(u, C_LINE));
}

/* List rows of 40 px from y = 58 (mockups 12, 13, 18). */
static void row(ui_t *u, lv_obj_t *s, int i, bool sel, const char *name, const char *val, ui_color_t vc, bool bold_val)
{
    int top = 58 + 40 * i;
    lv_color_t fg = sel ? P(u, C_ON_ACCENT) : P(u, C_FG);
    if (sel) ui_box(s, 0, top, UI_W, 38, P(u, C_ACCENT));
    ui_txt(s, ui_f.cn20, fg, 12, top + 26, AL_L, 150, name);
    if (val) ui_txt(s, bold_val ? ui_f.lat16 : ui_f.cn16, sel ? fg : P(u, vc), 228, top + 26, AL_R, 120, val);
    if (!sel) ui_box(s, 0, top + 38, UI_W, 2, P(u, C_LINE));
}

static void draw_boot(ui_t *u, lv_obj_t *s)
{
    ui_model_t *m = u->m;
    lv_color_t fg = P(u, C_FG);
    int dy = (UI_H - 320) / 2;                                    /* centred on taller screens */
    ui_txt(s, ui_f.cn24, fg, 120, 120 + dy, AL_C, 200, "OpenRide");
    ui_txt(s, ui_f.cn16, fg, 120, 146 + dy, AL_C, 200, m->fw_version ? m->fw_version : "");
    char b[32];
    snprintf(b, sizeof b, TX(BOOT_SENSORS_N), m->paired_sensors);
    struct { const char *k, *v; ui_color_t c; } it[] = {
        { TX(BOOT_LOC), m->loc == UI_LOC_SEARCH ? TX(LOC_SEARCHING) : TX(LOC_FIXED), m->loc == UI_LOC_SEARCH ? C_WARN_TXT : C_OK },
        { TX(BOOT_STORAGE), m->storage == UI_STO_OK ? TX(STO_OK) : m->storage == UI_STO_FULL ? TX(STO_FULL) : TX(STO_FAULT),
          m->storage == UI_STO_OK ? C_OK : C_ERR },
        { TX(BOOT_PHONE), m->phone == UI_PHONE_CONNECTED ? TX(CONNECTED) : m->phone == UI_PHONE_UNPAIRED ? TX(UNPAIRED) : TX(NOT_CONNECTED),
          m->phone == UI_PHONE_CONNECTED ? C_OK : C_FG },
        { TX(BOOT_SENSORS), b, C_FG },
    };
    for (int i = 0; i < 4; i++) {
        ui_txt(s, ui_f.cn16, fg, 40, 190 + dy + 26 * i, AL_L, 0, it[i].k);
        ui_txt(s, ui_f.cn16, P(u, it[i].c), 200, 190 + dy + 26 * i, AL_R, 120, it[i].v);
    }
    ui_frame(s, 40, UI_H - 28, 160, 8, 2, fg);
    ui_box(s, 42, UI_H - 26, 156 * m->boot_progress / 100, 4, fg);
}

static void fmt_field(ui_t *u, int f, char *b, size_t n) { ui_field_format(f, u->m->val[f], b, n, NULL); }

static void draw_pause(ui_t *u, lv_obj_t *s)
{
    lv_color_t fg = P(u, C_FG);
    char b[24];
    ui_box(s, 0, 24, UI_W, 40, P(u, C_FG2));    /* grey, so the black 菜单 tag on it stays apart */
    ui_txt(s, ui_f.cn24, P(u, C_BG), 120, 51, AL_C, 200, u->rec->state == REC_AUTO_PAUSED ? TX(AUTO_PAUSED) : TX(PAUSED));
    ui_txt(s, ui_f.cn16, fg, 6, 84, AL_L, 0, ui_fields[UI_F_TIMER_TIME].name);
    fmt_field(u, UI_F_TIMER_TIME, b, sizeof b);
    ui_txt(s, ui_num[NUM52], fg, 120, 130, AL_C, 236, b);
    ui_box(s, 0, 136, UI_W, 2, P(u, C_LINE));
    ui_txt(s, ui_f.cn16, fg, 6, 156, AL_L, 0, ui_fields[UI_F_DISTANCE].name);
    ui_txt(s, ui_f.cn16, fg, 234, 156, AL_R, 0, ui_fields[UI_F_DISTANCE].unit);
    fmt_field(u, UI_F_DISTANCE, b, sizeof b);
    ui_txt(s, ui_num[NUM52], fg, 120, 202, AL_C, 236, b);
    ui_box(s, 0, 208, UI_W, 2, P(u, C_LINE));
    ui_tag(s, 0, 36, 48, TX(TAG_MENU));
    if (u->rec->state == REC_PAUSED) ui_tag(s, 192, 224 * UI_H / 320, 48, TX(TAG_END));   /* beside K3 */
    ui_tag(s, 96, UI_H - 24, 48, TX(TAG_RESUME));
}

/* Ride summary after saving (ui.md §3, 2026-12-01): read-only, K1 or K4 back to the ride pages. */
static void draw_end(ui_t *u, lv_obj_t *s)
{
    static const ui_field_t f[] = { UI_F_DISTANCE, UI_F_TIMER_TIME, UI_F_AVG_SPEED, UI_F_ASCENT };
    title(u, s, TX(RIDE_SAVED));
    for (int i = 0; i < 4; i++) {
        char v[24], b[40];
        fmt_field(u, f[i], v, sizeof v);
        snprintf(b, sizeof b, "%s %s", v, ui_fields[f[i]].unit);
        row(u, s, i, false, ui_fields[f[i]].name, b, C_FG, true);
    }
    ui_tag(s, 0, 36, 48, TX(TAG_BACK));
    ui_tag(s, 96, UI_H - 24, 48, TX(TAG_BACK));
}

static const char *scheme_name(ui_scheme_t s) { return s == UI_SCHEME_AUTO ? TX(SCHEME_AUTO) : s == UI_SCHEME_DAY ? TX(SCHEME_DAY) : TX(SCHEME_NIGHT); }

static void draw_menu(ui_t *u, lv_obj_t *s)
{
    menu_item_t it[8];
    int n = menu_items(u, it);
    if (u->cursor >= n) u->cursor = n - 1;
    if (u->scroll > u->cursor) u->scroll = u->cursor;
    title(u, s, TX(MENU));
    for (int i = u->scroll; i < n && i < u->scroll + rows_visible(); i++) {
        const char *name = "", *val = NULL;
        switch (it[i]) {
        case MI_SCHEME: name = TX(SET_SCHEME); val = scheme_name(u->m->scheme); break;
        case MI_BACKLIGHT: name = TX(BACKLIGHT); val = u->m->backlight ? TX(ON) : TX(OFF); break;
        case MI_SENSORS: name = TX(SENSORS); break;
        case MI_SETTINGS: name = TX(SETTINGS); break;
        case MI_HEADING: name = TX(TOGGLE_HEADING); val = u->m->heading_up ? TX(HEADING_UP) : TX(NORTH_UP); break;
        case MI_STOP_NAV: name = TX(STOP_NAV); break;
        case MI_END_RIDE: name = TX(END_RIDE); break;
        }
        row(u, s, i - u->scroll, i == u->cursor, name, val, C_FG, false);
    }
    if (u->scroll + rows_visible() < n) ui_tri(s, 222, UI_H - 20, 234, UI_H - 20, 228, UI_H - 10, P(u, C_FG));
}

static void draw_settings(ui_t *u, lv_obj_t *s)
{
    ui_model_t *m = u->m;
    char pages[16];
    snprintf(pages, sizeof pages, TX(N_PAGES), m->layout.n_pages);
    const char *val[SETTINGS_N] = { pages, m->map_src == UI_MAP_OSM_VECTOR ? "OSM" : TX(AMAP), scheme_name(m->scheme), NULL,
                                    TX(AUTO_PAUSE), m->phone == UI_PHONE_CONNECTED ? TX(CONNECTED) : TX(NOT_CONNECTED), NULL };
    const char *name[SETTINGS_N] = { TX(SET_PAGES), TX(SET_MAP), TX(SET_SCHEME), TX(SET_ALERTS), TX(SET_RIDE), TX(SET_PHONE), TX(SET_SYSTEM) };
    title(u, s, TX(SETTINGS));
    for (int i = 0; i < rows_visible() && u->scroll + i < SETTINGS_N; i++)
        row(u, s, i, u->scroll + i == u->cursor, name[u->scroll + i], val[u->scroll + i], C_FG, false);
    if (u->scroll + rows_visible() < SETTINGS_N) ui_tri(s, 222, UI_H - 20, 234, UI_H - 20, 228, UI_H - 10, P(u, C_FG));
}

static void draw_sensors(ui_t *u, lv_obj_t *s)
{
    ui_model_t *m = u->m;
    static const ui_field_t live[UI_SENS_N] = { UI_F_HR, UI_F_POWER, UI_F_SPEED, UI_F_CADENCE };
    const char *name[SENSORS_N] = { TX(SENS_HR), TX(SENS_POWER), TX(SENS_SPEED), TX(SENS_CADENCE), TX(SET_PHONE), TX(SENS_SEARCH_NEW) };
    title(u, s, TX(SENSORS));
    for (int i = 0; i < SENSORS_N; i++) {
        char b[24];
        const char *v = NULL;
        ui_color_t c = C_FG;
        bool bold = false;
        if (i < UI_SENS_N) {
            switch (m->sens[i]) {
            case UI_SENS_CONNECTED:
                fmt_field(u, live[i], b, sizeof b);
                snprintf(b + strlen(b), sizeof b - strlen(b), " %s", ui_fields[live[i]].unit);
                v = b; c = C_OK; bold = true; break;
            case UI_SENS_SEARCHING: v = TX(SEARCHING); c = C_WARN_TXT; break;
            case UI_SENS_DISCONNECTED: v = TX(NOT_CONNECTED); c = C_ERR; break;
            case UI_SENS_UNPAIRED: v = TX(UNPAIRED); break;
            }
        } else if (i == 4) {
            v = m->phone == UI_PHONE_CONNECTED ? TX(CONNECTED) : m->phone == UI_PHONE_UNPAIRED ? TX(UNPAIRED) : TX(NOT_CONNECTED);
            c = m->phone == UI_PHONE_CONNECTED ? C_OK : m->phone == UI_PHONE_UNPAIRED ? C_FG : C_ERR;
        }
        row(u, s, i, i == u->cursor, name[i], v, c, bold);
    }
}

static void draw_usb(ui_t *u, lv_obj_t *s)
{
    ui_model_t *m = u->m;
    lv_color_t fg = P(u, C_FG);
    ui_frame(s, 88, 80, 64, 40, 4, fg);
    ui_frame(s, 102, 60, 36, 20, 4, fg);
    ui_box(s, 110, 66, 6, 8, fg);
    ui_box(s, 124, 66, 6, 8, fg);
    ui_txt(s, ui_f.cn24, fg, 120, 164, AL_C, 220, TX(USB_MODE));
    if (m->usb_saved_ride) ui_txt(s, ui_f.cn16, fg, 120, 194, AL_C, 220, TX(USB_SAVED));
    ui_txt(s, ui_f.cn16, fg, 120, 216, AL_C, 236, TX(USB_EJECT));
    int b0 = UI_H - 320;                                          /* the two rows stand at the bottom */
    ui_box(s, 0, 236 + b0, UI_W, 2, P(u, C_LINE));
    char b[16];
    const char *chg = m->charge == UI_CHG_PAUSED_TEMP ? TX(CHG_TEMP) : m->charge == UI_CHG_FULL ? TX(CHG_FULL) : TX(CHG_ON);
    ui_txt(s, ui_f.cn16, fg, 12, 264 + b0, AL_L, 0, chg);
    snprintf(b, sizeof b, "%d%%", m->battery_pct);
    ui_txt(s, ui_f.lat16, P(u, C_OK), 228, 264 + b0, AL_R, 0, b);
    ui_txt(s, ui_f.cn16, fg, 12, 294 + b0, AL_L, 0, TX(USB_FREE));
    snprintf(b, sizeof b, "%.1f GB", m->storage_free_gb);
    ui_txt(s, ui_f.lat16, fg, 228, 294 + b0, AL_R, 0, b);
}

/* ---- overlays ---- */
static void draw_turn_banner(ui_t *u, lv_obj_t *s)
{
    ui_model_t *m = u->m;
    char d[16], b[96];
    const char *unit = "m";
    /* day: an orange band, ink on it; night (B): a dark block, the arrow orange, the text light */
    bool night = ui_is_night(u);
    lv_color_t ink = night ? P(u, C_FG) : P(u, C_ON_ACCENT);
    if (night) { ui_box(s, 0, 24, UI_W, BAND_B - 24, P(u, C_BG)); lv_obj_set_style_radius(ui_box(s, 2, 26, 236, BAND_B - 28, P(u, C_CARD)), ui_px(6), 0); }
    else ui_box(s, 0, 24, UI_W, BAND_B - 26, P(u, C_ACCENT));
    ui_turn_arrow(s, m->turn_type, 8, 30, 1, night ? P(u, C_ACCENT) : ink);
    ui_field_format(UI_F_DIST_TO_TURN, m->turn_dist_m, d, sizeof d, &unit);
    ui_txt(s, ui_num[NUM34], ink, 64, 58, AL_L, 0, d);
    int w = ui_text_w(ui_num[NUM34], d);
    ui_txt(s, ui_f.cn16, ink, 64 + w + 4, 56, AL_L, 0, unit);
    snprintf(b, sizeof b, "%s %s", ui_turn_text(m->turn_type), m->next_road);
    int left = 64 + w + 4 + ui_text_w(ui_f.cn16, unit) + 8;
    ui_txt(s, ui_f.cn16, ink, 232, 56, AL_R, 232 - left, b);
}

/* Device banners (and the plugin body text) take up to two lines, then "…" (ui.md §11). */
static void two_lines(lv_obj_t *l)
{
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(l, 2 * ui_f.cn16->line_height);
}

/* A banner without a timer: shown while its condition holds. */
static void cond_banner(ui_t *u, lv_obj_t *s, const char *text)
{
    ui_box(s, 0, 24, UI_W, BAND_B - 26, P(u, C_BG));
    ui_box(s, 0, BAND_B - 2, UI_W, 2, P(u, C_LINE));
    ui_txt(s, ui_f.cn16, P(u, C_FG), 120, 58, AL_C, 232, text);
}

/* Height of a queued banner: device banners take a second line, plugin banners are taller (ui.md §11). */
static int banner_h(const ui_item_t *it)
{
    if (!it->plugin) return ui_text_w(ui_f.cn16, it->text) > 224 ? 56 + ui_line_h(ui_f.cn16) : 56;
    return ui_text_w(ui_f.cn16, it->text) > 216 ? 84 : 66;
}

static void draw_banner(ui_t *u, lv_obj_t *s, ui_item_t *it)
{
    if (!it->until_ms) it->until_ms = u->now + it->show_ms;         /* the time runs from when it is first seen */
    lv_color_t ink = it->plugin ? lv_color_black() : P(u, C_FG);
    char b[32];
    it->left_s = (int32_t)(it->until_ms - u->now) > 0 ? (it->until_ms - u->now + 999) / 1000 : 0;
    snprintf(b, sizeof b, TX(BANNER_CLOSE_IN), (unsigned)it->left_s);
    if (!it->plugin) {
        int h = banner_h(it);
        bool two = h > 56;
        ui_box(s, 0, 24, UI_W, h, P(u, C_BG));
        ui_box(s, 0, 24 + h - 2, UI_W, 2, P(u, C_LINE));
        ui_txt(s, ui_f.cn14, ink, 232, 40, AL_R, 80, b);
        lv_obj_t *l = ui_txt(s, ui_f.cn16, ink, two ? 8 : 120, 64, two ? AL_L : AL_C, 224, it->text);
        if (two) two_lines(l);
        return;
    }
    int h = banner_h(it);
    bool two = h > 66;
    ui_box(s, 0, 24, UI_W, h, P(u, C_WARN));
    ui_box(s, 0, 24 + h - 2, UI_W, 3, P(u, C_FG));
    ui_box(s, 0, 24, 8, h, P(u, C_LINK));
    ui_txt(s, ui_f.cn16, ink, 16, 46, AL_L, 140, it->title);
    ui_txt(s, ui_f.cn14, ink, 232, 46, AL_R, 80, b);
    lv_obj_t *l = ui_txt(s, ui_f.cn16, ink, 16, 76, AL_L, 216, it->text);
    if (two) two_lines(l);
}

static bool on_map(const ui_t *u) { return u->scr == UI_SCR_RING && page_kind(u, u->page) == PG_MAP; }

/* The turn card on the map page: the same arrow, distance and road in a band down to NEAR_B, so the route, the own
 * position and the two cells stay in view (XOSS NAV Pro keeps the rider above its turn pop-up, ui.md §7.1). */
static void draw_near_band(ui_t *u, lv_obj_t *s)
{
    ui_model_t *m = u->m;
    const char *unit = "m";
    char d[16], b[96];
    bool night = ui_is_night(u);
    lv_color_t ink = night ? P(u, C_FG) : P(u, C_ON_ACCENT);
    int h = NEAR_B - 24;
    if (night) { ui_box(s, 0, 24, UI_W, h, P(u, C_BG)); lv_obj_set_style_radius(ui_box(s, 2, 26, 236, h - 4, P(u, C_CARD)), ui_px(6), 0); }
    else ui_box(s, 0, 24, UI_W, h - 2, P(u, C_ACCENT));
    float k = 1.75f;                                          /* leaves room for "100 m" on both panels */
    int x0 = 8 + (int)(48 * k) + 4, cx = (x0 + 236) / 2;      /* right of the arrow: distance over the road */
    ui_turn_arrow(s, m->turn_type, 8, 24 + (h - (int)(48 * k)) / 2, k, night ? P(u, C_ACCENT) : ink);
    ui_field_format(UI_F_DIST_TO_TURN, m->turn_dist_m, d, sizeof d, &unit);
    int w = ui_text_w(ui_num[NUM72], d) + 4 + ui_text_w(ui_f.cn24, unit), dy = (h - 104) / 2;
    ui_txt(s, ui_num[NUM72], ink, cx - w / 2, 88 + dy, AL_L, 0, d);
    ui_txt(s, ui_f.cn24, ink, cx + w / 2, 88 + dy, AL_R, 0, unit);
    snprintf(b, sizeof b, "%s %s", ui_turn_text(m->turn_type), m->next_road);   /* as in the turn banner */
    ui_txt(s, ui_f.cn16, ink, cx, 116 + dy, AL_C, 236 - x0, b);
}

static void draw_card(ui_t *u, lv_obj_t *s, card_t c)
{
    ui_model_t *m = u->m;
    lv_color_t fg = P(u, C_FG);
    char b[96];
    if (c.kind == CARD_TURN && on_map(u)) draw_near_band(u, s);
    else if (c.kind == CARD_TURN) {
        const char *unit = "m";
        char d[16];
        int b0 = UI_H - 320;                                      /* the extra height goes to the arrow */
        float k = 3.4f + b0 / 48.0f;
        bool night = ui_is_night(u);                              /* night (B): no orange slab, an orange arrow */
        lv_color_t ink = night ? fg : P(u, C_ON_ACCENT);
        ui_box(s, 0, 24, UI_W, UI_H - 24, P(u, C_BG));
        if (!night) ui_box(s, 0, 24, UI_W, 224 + b0, P(u, C_ACCENT));
        ui_turn_arrow(s, m->turn_type, 40 - (int)(24 * (k - 3.4f)), 36, k, night ? P(u, C_ACCENT) : ink);   /* stays centred as it grows */
        ui_field_format(UI_F_DIST_TO_TURN, m->turn_dist_m, d, sizeof d, &unit);
        ui_txt(s, ui_num[NUM72], ink, 120, 234 + b0, AL_C, 0, d);
        ui_txt(s, ui_f.cn24, ink, 120 + ui_text_w(ui_num[NUM72], d) / 2 + 4, 234 + b0, AL_L, 0, unit);
        ui_txt(s, ui_f.cn24, fg, 120, 280 + b0, AL_C, 220, ui_turn_text(m->turn_type));
        snprintf(b, sizeof b, TX(ENTER_ROAD), m->next_road);
        ui_txt(s, ui_f.cn16, P(u, C_FG2), 120, 306 + b0, AL_C, 228, b);
    } else if (c.kind == CARD_OFFROUTE) {
        bool night = ui_is_night(u);
        lv_color_t ink = night ? P(u, C_ACCENT) : P(u, C_ON_ACCENT);
        if (night) { ui_box(s, 0, 24, UI_W, BAND_B - 24, P(u, C_BG)); lv_obj_set_style_radius(ui_box(s, 2, 26, 236, BAND_B - 28, P(u, C_CARD)), ui_px(6), 0); }
        else ui_box(s, 0, 24, UI_W, BAND_B - 24, P(u, C_ACCENT));
        ui_txt(s, ui_f.cn24, ink, 120, 50, AL_C, 220, TX(OFF_ROUTE));
        const char *l2 = m->nav == UI_NAV_REROUTING ? TX(REROUTING) : m->nav == UI_NAV_REROUTE_FAILED ? TX(REROUTE_FAILED)
                       : m->nav == UI_NAV_SELF_OFF ? TX(PHONE_NOT_CONNECTED) : TX(WAIT_REROUTE);
        ui_txt(s, ui_f.cn16, night ? fg : ink, 120, 72, AL_C, 228, l2);
    } else if (c.kind == CARD_LOW10 || c.kind == CARD_LOW3) {
        bool last = c.kind == CARD_LOW3;
        int dy = (UI_H - 320) / 2;
        ui_box(s, 0, 24, UI_W, UI_H - 24, P(u, C_BG));
        ui_frame(s, 4, 28, 232, UI_H - 58, 4, P(u, C_ERR));
        snprintf(b, sizeof b, TX(BATTERY_PCT), m->battery_pct);
        ui_txt(s, ui_f.cn24, P(u, C_ERR), 120, 140 + dy, AL_C, 200, b);
        if (last) {
            uint32_t left = u->low3_since ? (LOW3_MS - (u->now - u->low3_since) + 999) / 1000 : LOW3_MS / 1000;
            snprintf(b, sizeof b, TX(SHUTDOWN_IN), (unsigned)left);
            ui_txt(s, ui_f.cn16, fg, 120, 170 + dy, AL_C, 220, b);
            ui_tag(s, 80, UI_H - 24, 80, TX(TAG_SHUTDOWN_NOW));
        } else {
            snprintf(b, sizeof b, TX(REMAINING), (unsigned)(m->remaining_min / 60), (unsigned)(m->remaining_min % 60));
            ui_txt(s, ui_f.cn16, fg, 120, 170 + dy, AL_C, 220, b);
            if (m->backlight) {
                snprintf(b, sizeof b, TX(BACKLIGHT_GAIN), (unsigned)m->backlight_gain_min);
                ui_txt(s, ui_f.cn16, fg, 120, 198 + dy, AL_C, 220, b);
                ui_tag(s, 88, UI_H - 24, 64, TX(TAG_BACKLIGHT_OFF));
            }
            ui_tag(s, 0, 36, 64, TX(TAG_OK));
        }
    } else if (c.kind == CARD_DEVICE) {                    /* storage stopped the ride */
        int dy = (UI_H - 320) / 2;
        ui_box(s, 0, 24, UI_W, UI_H - 24, P(u, C_BG));
        ui_frame(s, 4, 28, 232, UI_H - 58, 4, P(u, C_ERR));
        ui_txt(s, ui_f.cn24, P(u, C_ERR), 120, 140 + dy, AL_C, 200, c.item->title);
        lv_obj_t *l = ui_txt(s, ui_f.cn16, fg, 120, 170 + dy, AL_C, 200, c.item->text);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_height(l, LV_SIZE_CONTENT);
        ui_tag(s, 0, 36, 64, TX(TAG_OK));
    } else if (c.item) {                                   /* plugin URGENT */
        ui_box(s, 0, 24, UI_W, UI_H - 24, P(u, C_BG));
        ui_box(s, 14, 60, 212, 180, P(u, C_WARN));
        ui_frame(s, 14, 60, 212, 180, 4, lv_color_black());
        ui_box(s, 18, 64, 8, 172, P(u, C_LINK));
        ui_txt(s, ui_f.cn16, lv_color_black(), 34, 92, AL_L, 186, c.item->title);
        lv_obj_t *l = ui_txt(s, ui_f.cn16, lv_color_black(), 34, 124, AL_L, 186, c.item->text);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_height(l, LV_SIZE_CONTENT);
        ui_tag(s, 0, 36, 64, TX(TAG_OK));
    }
}

/* ---- refresh ---- */
/* Side bar on the left edge, under the top band (ui.md §7, proposal). A car behind (radar threat > 0) takes it at
 * once and keeps it SIDE_RADAR_HOLD_MS after the last one, so a car at the edge of range does not make it flicker.
 * Otherwise, navigating: the route as a difficulty bar, start at the foot, finish at the top (ahead is up, as on the
 * heading-up map and the radar), ridden part grey, the rider a notch pointing in. Not navigating: the ride's time in
 * heart-rate zones, or power zones without heart rate. A radar with nothing else to show: its green bar. */
#define RADAR_BAR_W 8
#define SIDE_BAR_W 6
#define SIDE_RADAR_HOLD_MS 3000
#define RADAR_BAR_M 200.0f         /* the ANT+ range limit is about 196 m (research/radar.md 2.1) */
static void draw_radar(ui_t *u, lv_obj_t *s, int top)
{
    const ui_model_t *m = u->m;
    ui_color_t c = m->radar == 2 ? C_ERR : m->radar == 1 ? C_WARN : C_OK;
    int h = UI_H - top;
    ui_box(s, 0, top, RADAR_BAR_W, h, P(u, c));
    for (int i = 0; i < m->radar_n && i < 8; i++) {
        int d = m->radar_cars[i].threat == 2 ? 14 : 10;
        int y = top + (int)(fminf(fmaxf(m->radar_cars[i].range_m / RADAR_BAR_M, 0), 1) * (h - d));
        lv_obj_t *o = ui_box(s, (RADAR_BAR_W - d) / 2 + 1, y, d, d, P(u, C_FG));
        lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(o, 2, 0);
        lv_obj_set_style_border_color(o, P(u, C_BG), 0);
    }
}

static bool navigating(const ui_model_t *m) { return m->nav != UI_NAV_NONE && m->nav != UI_NAV_PAUSED && m->nav != UI_NAV_ARRIVED; }

static void draw_route_bar(ui_t *u, lv_obj_t *s, int top)
{
    const ui_model_t *m = u->m;
    int n = m->plan_n, h = UI_H - top;
    float done = fminf(fmaxf(m->plan_done, 0), 1);
    int yp = UI_H - (int)lroundf(done * h);                         /* the rider; start at the foot */
    for (int i = 0; i < n; i++) {
        int y1 = UI_H - h * i / n, y0 = UI_H - h * (i + 1) / n;
        if (y0 >= yp) continue;                                       /* ridden: the grey below */
        int lvl = m->plan_level[i] >= 1 && m->plan_level[i] <= 7 ? m->plan_level[i] : 1;
        /* W' expected spent: a notch, half the width, so it does not rest on colour */
        ui_box(s, 0, y0, m->plan_low[i] ? SIDE_BAR_W / 2 : SIDE_BAR_W, (y1 < yp ? y1 : yp) - y0, lv_color_hex(ui_zone_rgb[lvl]));
    }
    if (yp < UI_H) ui_box(s, 0, yp, SIDE_BAR_W, UI_H - yp, P(u, ui_is_night(u) ? C_LINE : C_FG2));
    ui_tri(s, 0, yp - 6, 0, yp + 6, SIDE_BAR_W + 3, yp, P(u, C_FG));
}

static void draw_zone_bar(ui_t *u, lv_obj_t *s, int top)
{
    const ui_model_t *m = u->m;
    int nz = m->zone_hr ? 5 : 7, h = UI_H - top, y = UI_H;
    uint32_t total = 0, acc = 0;
    for (int z = 1; z <= nz; z++) total += m->zone_s[z];
    if (!total) return;                                              /* time only in zones above nz */
    for (int z = 1; z <= nz; z++) {                                  /* Z1 at the foot */
        acc += m->zone_s[z];
        int y0 = UI_H - (int)((uint64_t)h * acc / total);
        if (y0 < y) ui_box(s, 0, y0, SIDE_BAR_W, y - y0, lv_color_hex(ui_zone_rgb[z]));
        y = y0;
    }
}

static void draw_side(ui_t *u, lv_obj_t *s)
{
    const ui_model_t *m = u->m;
    int top = u->top_b;
    uint32_t zones = 0;
    for (int z = 1; z <= 7; z++) zones += m->zone_s[z];
    if (m->radar_on && m->radar > 0) { u->radar_ms = u->now; u->radar_seen = true; }
    bool car = m->radar_on && u->radar_seen && u->now - u->radar_ms < SIDE_RADAR_HOLD_MS;
    u->side = car ? SIDE_RADAR : navigating(m) && m->plan_n ? SIDE_ROUTE : zones ? SIDE_ZONES
            : m->radar_on ? SIDE_RADAR : SIDE_NONE;
    if (u->side == SIDE_RADAR) draw_radar(u, s, top);
    else if (u->side == SIDE_ROUTE) draw_route_bar(u, s, top);
    else if (u->side == SIDE_ZONES) draw_zone_bar(u, s, top);
}

static void draw_ring(ui_t *u, lv_obj_t *s)
{
    switch (page_kind(u, u->page)) {
    case PG_DATA: {
        const ui_layout_t *l = &u->m->layout;
        ui_draw_cells(u, s, 0, u->top_b, UI_W, UI_H - u->top_b, l->page[u->page].field, l->page[u->page].n);
        break;
    }
    case PG_MAP: ui_draw_map(u, s); break;
    case PG_CLIMB: ui_draw_climb(u, s); break;
    case PG_LAPS: ui_draw_laps(u, s); break;
    }
    if (page_kind(u, u->page) == PG_DATA || page_kind(u, u->page) == PG_MAP) draw_side(u, s);
}

void ui_refresh(ui_t *u)
{
    ui_model_t *m = u->m;
    sync_screen(u);
    follow_model(u);
    if (u->page >= ui_ring_len(u)) u->page = ui_ring_len(u) - 1;   /* fewer pages after a layout change */
    card_t top = !u->booted ? (card_t){ 0 } : top_card(u);
    if (top.key && top.key != u->last_card && m->screen_off) { m->screen_off = false; u->input_ms = u->now; }  /* cards wake, banners do not */
    u->last_card = top.key;
    u->pal = ui_is_night(u) ? theme_night : theme_day;
    lv_obj_t *s = lv_display_get_screen_active(u->disp);
    lv_obj_clean(s);
    lv_obj_remove_style_all(s);
    lv_obj_set_style_bg_color(s, P(u, C_BG), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
    if (m->screen_off) { lv_obj_set_style_bg_color(s, lv_color_black(), 0); return; }   /* panel off */
    if (m->storage == UI_STO_USB) { draw_usb(u, s); ui_draw_status(u, s); return; }
    if (u->rec->state == REC_SAVING) {
        ui_txt(s, ui_f.cn24, P(u, C_FG), 120, UI_H / 2 + 10, AL_C, 220, TX(SAVING));
        ui_draw_status(u, s);
        return;
    }
    if (!u->booted || u->scr == UI_SCR_BOOT) { draw_boot(u, s); return; }
    /* queued banners compete with two condition banners: rerouting after the off-route card was
     * closed (ui.md §8) and the far turn */
    enum { OV_NONE, OV_REROUTE, OV_TURN, OV_QUEUED } ov = OV_NONE;
    ui_item_t *best = NULL;
    if (!top.key) {
        for (int i = 0; i < u->n_queue; i++)
            if (!u->queue[i].card && (!best || u->queue[i].prio > best->prio)) best = &u->queue[i];
        int bp = best ? best->prio : -1;
        if (m->nav == UI_NAV_REROUTING && bp < PRIO_SAFETY) ov = OV_REROUTE;
        else if (ui_turn_within(m, UI_TURN_BANNER_M) && bp < PRIO_TURN) ov = OV_TURN;
        else if (best) ov = OV_QUEUED;
    }
    int band = top.key ? (top.kind == CARD_OFFROUTE ? BAND_B : top.kind == CARD_TURN && on_map(u) ? NEAR_B : 0)
             : ov == OV_QUEUED ? 24 + banner_h(best) : ov != OV_NONE ? BAND_B : 0;
    if (band) { u->top_b = band; u->band_ms = u->now; u->band_page = u->page; }
    else if (top.key || u->page != u->band_page || u->now - u->band_ms >= BAND_HOLD_MS)
        u->top_b = 24;                                  /* full-screen cards hide the page; another page lays out anew */
    switch (u->scr) {
    case UI_SCR_RING: draw_ring(u, s); break;
    case UI_SCR_PAUSE: draw_pause(u, s); break;
    case UI_SCR_END: draw_end(u, s); break;
    case UI_SCR_MENU: draw_menu(u, s); break;
    case UI_SCR_SETTINGS: draw_settings(u, s); break;
    case UI_SCR_SENSORS: draw_sensors(u, s); break;
    default: break;
    }
    if (top.key) draw_card(u, s, top);
    else if (ov == OV_REROUTE) cond_banner(u, s, TX(REROUTING));
    else if (ov == OV_TURN) draw_turn_banner(u, s);
    else if (ov == OV_QUEUED) draw_banner(u, s, best);
    ui_draw_status(u, s);
}
