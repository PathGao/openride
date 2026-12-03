/* Device UI (docs/design/ui.md) on LVGL 9. The UI only projects ui_model_t and the recording state;
 * whoever owns the facts (services on the device, the simulator on a PC) fills the model and calls
 * ui_refresh(). Keys come in raw (down/up with a timestamp); timing lives in ui_tick. */
#ifndef OPENRIDE_UI_H
#define OPENRIDE_UI_H
#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"
#include "rec.h"
#include "cue.h"
#include "hal_compose.h"
#include "ui_fields.h"
#include "proto/openride/link/device.pb.h"

/* Panels the UI lays out for (ui.md §1.1): 240x320 (2.8") and 320x480 (3.5"); the size comes from the display. */
#define UI_PX_W_MAX 320
#define UI_PX_H_MAX 480

typedef enum { UI_K1, UI_K2, UI_K3, UI_K4, UI_K5, UI_KEYS } ui_key_t;   /* K5: left custom key (ui.md §4) */

/* ui.md §3.1 enums. Values that mirror a protocol enum keep its order. */
typedef enum { UI_LOC_SEARCH, UI_LOC_FIX, UI_LOC_DR, UI_LOC_PHONE } ui_loc_t;
typedef enum { UI_PHONE_UNPAIRED, UI_PHONE_PAIRING, UI_PHONE_DISCONNECTED, UI_PHONE_CONNECTED, UI_PHONE_INCOMPATIBLE } ui_phone_t;
typedef enum { UI_CHG_DISCHARGING, UI_CHG_CHARGING, UI_CHG_FULL, UI_CHG_PAUSED_TEMP } ui_charge_t;
typedef enum { UI_STO_OK, UI_STO_FAULT, UI_STO_FULL, UI_STO_USB } ui_storage_t;
typedef enum { UI_SCHEME_AUTO, UI_SCHEME_DAY, UI_SCHEME_NIGHT } ui_scheme_t;
typedef enum {                 /* NavStatus values, then the two the device decides alone */
    UI_NAV_NONE, UI_NAV_ACTIVE, UI_NAV_OFF_ROUTE, UI_NAV_REROUTING, UI_NAV_REROUTE_FAILED, UI_NAV_ARRIVED,
    UI_NAV_PAUSED, UI_NAV_SELF, UI_NAV_SELF_OFF,
} ui_nav_t;
/* Base map source of the frame on screen (ui.md §7 table). */
typedef enum { UI_MAP_AMAP_SDK, UI_MAP_AMAP_STATIC, UI_MAP_OSM_RASTER, UI_MAP_KEPT, UI_MAP_OSM_VECTOR, UI_MAP_NONE } ui_map_src_t;
/* Why there is no base map (ui.md §7 "无底图"). */
typedef enum { UI_NOMAP_WAIT_FIX, UI_NOMAP_NO_DATA, UI_NOMAP_LOADING, UI_NOMAP_WAIT_PHONE, UI_NOMAP_VERSION } ui_nomap_t;
/* openride_link_ManeuverType values used for arrows. */
enum { UI_TURN_STRAIGHT = 1, UI_TURN_LEFT = 2, UI_TURN_RIGHT = 3, UI_TURN_UTURN = 8, UI_TURN_ARRIVE = 13 };

typedef struct { double lat, lon; } ui_pt_t;
typedef struct { uint8_t threat, side; float range_m; } ui_radar_car_t;   /* RadarThreat, Side */

typedef struct {               /* a raster frame as the phone sent it (PROTOCOL §13.4 MapFrameMeta) */
    hal_img_t img;
    ui_pt_t center;            /* WGS-84 at the image centre */
    float m_per_px;
    float bearing_deg;         /* up direction of the image, clockwise from north; 0 = north up */
} ui_map_frame_t;

/* OSM vector renderer hook (FIRMWARE §5.4): fills a north-up canvas around `center`. up_deg is the bearing the
 * canvas will be turned to point up, so labels come out upright. Not written yet; NULL shows the placeholder. */
typedef bool (*ui_map_vec_fn)(void *ctx, ui_pt_t center, float m_per_px, float up_deg, hal_img_t *canvas);
/* hal_compose_rotate_scale or an ePicasso wrapper; the software one is the default. */
typedef void (*ui_rotate_fn)(const hal_img_t *src, float sx, float sy, int angle_0p1deg, float scale,
                             hal_img_t *dst, int dx, int dy, uint16_t bg);

typedef enum { UI_SENS_UNPAIRED, UI_SENS_SEARCHING, UI_SENS_DISCONNECTED, UI_SENS_CONNECTED } ui_sens_state_t;
typedef enum { UI_SENS_HR, UI_SENS_POWER, UI_SENS_SPEED, UI_SENS_CADENCE, UI_SENS_N } ui_sens_kind_t;

typedef struct { uint32_t time_s; float dist_m, avg_power_w; } ui_lap_t;

#define UI_MAX_LAPS  32
#define UI_MAX_PROFILE 64
#define UI_PLAN_N 96

typedef struct {
    /* status */
    int32_t clock_min;                 /* minutes since local midnight, -1 = RTC never set */
    ui_loc_t loc;
    bool dr_lost;                      /* FIRMWARE §7.2 DR_LOST: hollow position marker */
    ui_phone_t phone;
    ui_sens_state_t sens[UI_SENS_N];
    uint8_t battery_pct;
    ui_charge_t charge;
    bool backlight;                    /* while the screen is on; the UI writes it (menu, 10 % card) */
    bool screen_off;                   /* ui.md §3.2 熄屏: the UI writes it (idle timeout, wake), the owner powers the panel */
    ui_storage_t storage;
    float storage_free_gb;
    bool usb_saved_ride;               /* a ride was saved on the way into USB mode */
    ui_scheme_t scheme;
    bool night_now;                    /* AUTO resolved by sunrise/sunset */
    uint8_t light_rule;                /* light edge data colour: CUE_RULE_* (App setting, not in the protocol yet) */
    uint8_t radar;                     /* RadarThreat: the highest of all targets */
    bool radar_on;                     /* a radar is connected: the bar on the left (ui.md §7) */
    uint8_t radar_n;
    ui_radar_car_t radar_cars[8];      /* near to far */
    /* side bar (ui.md §7): the route plan while navigating, else the time in zones */
    uint8_t plan_n;                    /* route segments, start first, 0 = no plan; the owner merges a longer route */
    uint8_t plan_level[UI_PLAN_N];     /* 1..7 into ui_zone_rgb (model_plan) */
    bool plan_low[UI_PLAN_N];          /* W'bal expected under 25 % */
    float plan_done;                   /* share of the route ridden, 0..1 */
    uint32_t zone_s[8];                /* seconds in zones 1..7 this ride */
    bool zone_hr;                      /* zone_s counts heart-rate zones (Z1..Z5), else power zones (Z1..Z7) */
    uint8_t shift;                     /* ShiftDirection from the ride model */
    uint8_t key5[3];                   /* Settings.key5_short / _double / _long, openride_link_KeyAction values */
    /* fields: NaN = no value (shows "--"); stale/disconnected sensors get the orange label */
    float val[UI_F_COUNT];
    uint32_t stale_mask[(UI_F_COUNT + 31) / 32];
    /* data pages */
    ui_layout_t layout;
    uint8_t map_cells[2];              /* bottom row of the map page */
    /* plugin cells (ui.md §12), slots as numbered in layout.plugin_ref; stale ones are in plugin_stale */
    char plugin_label[UI_MAX_PLUGIN][37], plugin_unit[UI_MAX_PLUGIN][19];
    float plugin_val[UI_MAX_PLUGIN];
    uint8_t plugin_decimals[UI_MAX_PLUGIN];
    uint8_t plugin_stale;              /* bit per slot */
    /* navigation */
    ui_nav_t nav;
    int turn_type;
    float turn_dist_m;                 /* to the next maneuver, NaN without one */
    char next_road[65];
    ui_pt_t route[256];
    uint16_t route_n;
    /* map */
    ui_pt_t pos;
    float heading_deg;                 /* frozen at low speed by fusion */
    ui_map_src_t map_src;
    ui_nomap_t nomap;
    const ui_map_frame_t *frame;       /* frame on screen, NULL = none */
    float map_m_per_px;                /* zoom of the view */
    bool heading_up;
    /* climb (ui.md §9) */
    uint8_t climb_idx, climb_count;
    float climb_len_m, climb_avg_grade, climb_done_m;
    float profile[UI_MAX_PROFILE];     /* elevation every climb_len_m/(n-1) */
    uint8_t profile_n;
    /* laps */
    ui_lap_t laps[UI_MAX_LAPS];
    uint8_t n_laps;                    /* finished laps; the current one is in the fields */
    /* low battery */
    uint32_t remaining_min, backlight_gain_min;
    /* boot self-test */
    uint8_t boot_progress;             /* 0..100 */
    uint8_t paired_sensors;
    const char *fw_version;
} ui_model_t;

typedef struct ui ui_t;

ui_t *ui_create(lv_display_t *disp, ui_model_t *model, rec_t *rec);
void ui_set_rotate(ui_t *u, ui_rotate_fn fn);
void ui_set_map_vec(ui_t *u, ui_map_vec_fn fn, void *ctx);
/* Rebuild the screen from the model. Call after the model changed (1 Hz is enough for data pages). */
void ui_refresh(ui_t *u);
void ui_key(ui_t *u, ui_key_t k, bool down, uint32_t now_ms);
void ui_tick(ui_t *u, uint32_t now_ms);            /* long presses, hold progress, banner timeouts */
/* Recording actions the UI caused (save, lap...): the owner performs them. Cleared by the call. */
rec_actions_t ui_take_rec_actions(ui_t *u);
bool ui_take_stop_nav(ui_t *u);                    /* quick menu "停止导航": send NavControl{STOP} */
/* A K5 action the owner performs (KEY_ACTION_MARK, _PLUGIN, _BELL), 0 = none. Cleared by the call. The UI does
 * lap, map page, zoom and backlight itself. */
int ui_take_key_action(ui_t *u);
/* K5 short / double / long until Settings are stored (ui.md §4 proposal): bell, map page, mark. */
extern const uint8_t ui_key5_default[3];
/* The state the light edge and prompt sounds follow (core/cue.h), as the screen shows it. */
void ui_cue_in(const ui_t *u, cue_in_t *out);
void ui_boot_done(ui_t *u, uint32_t now_ms);
void ui_wake(ui_t *u, uint32_t now_ms);            /* IMU saw movement (ui.md §3.2): screen on, no key action */
/* The rec owner got rec_actions_t.stopped (storage failed while recording): card from model.storage. */
void ui_storage_stopped(ui_t *u, uint32_t now_ms);

/* Overlays (ui.md §11). Keyed by id: the same id replaces the shown or queued one. */
typedef enum { UI_ALERT_INFO, UI_ALERT_WARNING, UI_ALERT_URGENT } ui_alert_level_t;
void ui_plugin_alert(ui_t *u, uint32_t id, ui_alert_level_t lv, const char *title, const char *text,
                     uint32_t display_s, uint32_t now_ms);
void ui_plugin_alert_dismiss(ui_t *u, uint32_t id);
/* Device banners the owner raises (lap, layout file error, start prompt). Phone, sensor and arrival banners
 * follow the model by themselves. */
void ui_banner(ui_t *u, uint32_t id, const char *text, uint32_t now_ms);
/* Boot self-test result (core/selftest.h, R4): one banner per broken part, bit per selftest_part_t. Storage is left out:
 * it has its own fault banner (ui.md §3.2). */
void ui_selftest(ui_t *u, uint8_t broken, uint32_t now_ms);
/* The battery reached its cut-off (core/power.h, R2): the same path as K1 held 3 s, without waiting for a key. */
void ui_power_off(ui_t *u, uint32_t now_ms);

/* Screens reachable for screenshots and tests. */
typedef enum {
    UI_SCR_BOOT, UI_SCR_RING, UI_SCR_PAUSE, UI_SCR_END /* ride summary after saving */, UI_SCR_MENU, UI_SCR_SETTINGS,
    UI_SCR_SENSORS,
} ui_screen_t;
ui_screen_t ui_screen(const ui_t *u);
int ui_page(const ui_t *u);                        /* index in the ring */
int ui_ring_len(const ui_t *u);
/* A still of a steady ride: the next frame turns the map to the heading at once instead of after MAP_ROT_MIN_MS. */
void ui_map_settle(ui_t *u);

/* Fonts, loaded once before ui_create (ui_draw.c). The full Chinese table is a binary font in one or more parts: pass
 * the bytes of ui_font_cn<ui_full_font_px(panel width)>.bin (16 px, 240-wide panels) or of ui_font_cn21a.bin and
 * ui_font_cn21b.bin (21 px, 320-wide panels), in that order; later parts are the earlier ones' fallback. */
int ui_full_font_px(int panel_w);
bool ui_fonts_init(const void *const bin[], const uint32_t size[], int n);

#endif
