/* openride PC simulator (FIRMWARE §5.6).
 *   openride_sim                                  window with the mockup numbers
 *   openride_sim --replay DIR [--speed 4]         window driven by a RECORDING.md replay (unpacked .orrec.zip)
 *   openride_sim --shots DIR                      every page as a PNG, named like the mockups
 *   --size 320x480                                lay out for the 3.5" panel instead of the 2.8" 240x320 (ui.md §1.1);
 *                                                 and draw the light edge pictures on the longer 3.5" body
 *   openride_sim --replay DIR --headless --shots DIR   whole replay at full speed, checks the numbers move
 *   openride_sim --make-replay DIR                write the synthetic replay
 *   openride_sim --make-tunnel DIR                write the synthetic tunnel ride (FIRMWARE §7.2, host_test/tunnel_ride.c)
 *   openride_sim --replay DIR --headless --tunnel --shots DIR   tunnel ride: checks dead reckoning and the rejoin
 *   --layout FILE                                 data pages from a /config/layout.json
 *   --map FILE                                    OSM vector map (Mapsforge .map) for the OSM map page; default
 *                                                 SIM_MAP_FILE (fetched by firmware/tools/fetch_testmap.sh)
 *   --mirror DIR                                  with --shots: also write every flushed rectangle as the board's
 *                                                 USB mirror stream (DIR/stream.bin) and the last screen
 *                                                 (DIR/screen.rgb565), the sample Tools/frame_viewer is tested on
 * Keys: Esc/Q = K1 电源·返回, Up/W = K2 ▲, Down/S = K3 ▼, Enter/Space = K4 开始·确认, Left/X = K5 自定义.
 * Debug: N 配色, U U 盘, B 电量, P 手机连接, A 插件提醒, F 存储故障, M 车动了（唤醒）, R 来车（无/接近/快速）,
 *        G 换挡建议（重/轻）.
 * The window shows the light edge in a second window; the speaker plays through the PC's sound card. With --shots the
 * 3x-light-*.png pictures are the whole front: light edge and screen (design/light.md, as light-preview.html draws it). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lvgl.h"
#include "src/libs/lodepng/lodepng.h"
#include "sim.h"
#include "ui_internal.h"
#include "mirror.h"
#include "audio.h"
#include "cue.h"
#include "voice.h"
#include "tunnel_ride.h"
#ifdef OPENRIDE_SDL
#include <SDL.h>
#endif
#ifdef _WIN32
#include <direct.h>
#define mkdir(d) _mkdir(d)
#else
#include <sys/stat.h>
#define mkdir(d) mkdir(d, 0777)
#endif

static ui_model_t m;
static rec_t rec;
static ui_t *u;
static lv_display_t *disp;
static uint16_t fb[UI_PX_W_MAX * UI_PX_H_MAX];
static int W = 240, H = 320;              /* panel in pixels, --size */
static uint32_t vt;                       /* virtual clock for headless runs */
static uint32_t save_due;
static bool quit;
static sim_replay_t *rp;
static bool map_loaded;                   /* a .map opened: the OSM map pages show real data */
/* the light and audio threads' side */
static light_t light;
static light_px_t edge[LIGHT_NL];
static cue_t cues;
static audio_t audio;
static voice_rx_t vrx;
static uint32_t audio_dev;                /* SDL audio device, 0 = none (headless) */
static uint32_t voice_clip_id;
static float last_turn_m = NAN;

static uint32_t vtick(void) { return vt; }
static FILE *mirror_out;
static uint32_t mirror_seq;

/* Headless rendering is DIRECT into fb: the flushed area is the part of fb that changed. It goes out in
 * 40-line bands, as the device's partial render buffers send it (services/svc_ui.c). */
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    for (int y0 = a->y1; mirror_out && y0 <= a->y2; y0 += 40) {
        static uint16_t rect[UI_PX_W_MAX * 40];
        int w = lv_area_get_width(a), h = a->y2 - y0 + 1 < 40 ? a->y2 - y0 + 1 : 40;
        bool last = lv_display_flush_is_last(d) && y0 + h > a->y2;
        mirror_rect_t r = { mirror_seq, (uint16_t)a->x1, (uint16_t)y0, (uint16_t)w, (uint16_t)h, MIRROR_RGB565,
                            last ? MIRROR_LAST : 0, (uint32_t)w * h * 2 };
        uint8_t hdr[MIRROR_HDR];
        for (int y = 0; y < h; y++) memcpy(&rect[y * w], &fb[(y0 + y) * W + a->x1], (size_t)w * 2);
        mirror_header(hdr, &r);
        fwrite(hdr, 1, sizeof hdr, mirror_out);
        fwrite(rect, 2, (size_t)w * h, mirror_out);
        if (last) mirror_seq++;
    }
    lv_display_flush_ready(d);
}

static bool save_png(const char *dir, const char *name)
{
    static uint8_t rgb[UI_PX_W_MAX * UI_PX_H_MAX * 3];
    char path[512];
    for (int i = 0; i < W * H; i++) {
        uint16_t p = fb[i];
        rgb[3 * i] = (uint8_t)((p >> 11) * 255 / 31);
        rgb[3 * i + 1] = (uint8_t)(((p >> 5) & 63) * 255 / 63);
        rgb[3 * i + 2] = (uint8_t)((p & 31) * 255 / 31);
    }
    snprintf(path, sizeof path, "%s/%s.png", dir, name);
    unsigned char *png;
    size_t n;
    unsigned e = lodepng_encode24(&png, &n, rgb, (unsigned)W, (unsigned)H);   /* LVGL's lodepng writes files through lv_fs: encode to memory */
    FILE *f = e ? NULL : fopen(path, "wb");
    bool ok = f && fwrite(png, 1, n, f) == n;
    if (f) fclose(f);
    if (!e) lv_free(png);
    if (ok) printf("wrote %s\n", path); else fprintf(stderr, "%s: %s\n", path, e ? lodepng_error_text(e) : "cannot write");
    return ok;
}

static bool save_rgb(const char *dir, const char *name, const uint8_t *rgb, unsigned w, unsigned h)
{
    char path[512];
    unsigned char *png;
    size_t n;
    snprintf(path, sizeof path, "%s/%s.png", dir, name);
    unsigned e = lodepng_encode24(&png, &n, rgb, w, h);
    FILE *f = e ? NULL : fopen(path, "wb");
    bool ok = f && fwrite(png, 1, n, f) == n;
    if (f) fclose(f);
    if (!e) lv_free(png);
    if (ok) printf("wrote %s\n", path); else fprintf(stderr, "%s: cannot write\n", path);
    return ok;
}

/* The phone's side of a navigation prompt: it would be TTS of the AMap text; here a short two-tone phrase, ADPCM
 * coded and sent as VoiceClip pieces through the same receive slot as on the device (PROTOCOL §13.13). */
static void fake_voice(void)
{
    static int16_t pcm[AUDIO_RATE];
    static uint8_t enc[VOICE_MAX_BYTES];
    for (int i = 0; i < AUDIO_RATE; i++) {
        float t = (float)i / AUDIO_RATE, f = t < 0.45f ? 520 : 660, env = sinf(3.14159f * fmodf(t, 0.5f) / 0.5f);
        pcm[i] = (int16_t)(6000 * env * sinf(6.2831853f * f * t));
    }
    size_t n = adpcm_encode(pcm, AUDIO_RATE, enc, sizeof enc);
    uint32_t id = ++voice_clip_id;
    for (uint32_t seq = 0, off = 0; off < n; seq++) {
        uint32_t len = n - off > 200 ? 200 : (uint32_t)(n - off);
        voice_msg_t vm = { id, seq, off + len == n, 2 /* IMA ADPCM */, 0 /* VOICE_NAV */, 1000, enc + off, len };
        if (voice_rx_feed(&vrx, &vm) == VOICE_DONE) audio_clip(&audio, vrx.codec, vrx.purpose, vrx.buf, vrx.n);
        off += len;
    }
}

/* Cues from the screen's state to the light edge and the speaker, then one engine step; also the speaker output. */
static void cues_tick(uint32_t dt)
{
    cue_in_t ci;
    cue_out_t co;
    ui_cue_in(u, &ci);
    cue_step(&cues, &ci, &co);
    cue_apply_light(&co, &light);
    if (co.night_changed) light_set_night(&light, ci.night);
    for (int i = 0; i < co.n_prompt; i++) audio_prompt(&audio, (audio_prompt_t)co.prompt[i], co.always[i]);
    int act = ui_take_key_action(u);
    if (act == 7) audio_prompt(&audio, AUDIO_BELL, false);          /* KEY_ACTION_BELL */
    if (act == 5) audio_prompt(&audio, AUDIO_SHORT, false);         /* KEY_ACTION_MARK: the FIT marker comes with rec */
    if (cue_turn_period(m.turn_dist_m) && !cue_turn_period(last_turn_m)) fake_voice();
    last_turn_m = m.turn_dist_m;
    light_step(&light, dt, edge);
    static int16_t pcm[AUDIO_RATE / 10];
    size_t want = (size_t)dt * (AUDIO_RATE / 1000), got = audio_render(&audio, pcm, want < sizeof pcm / 2 ? want : sizeof pcm / 2, vt);
#ifdef OPENRIDE_SDL
    if (audio_dev && got) SDL_QueueAudio(audio_dev, pcm, (uint32_t)got * 2);
#else
    (void)got;
#endif
}

static bool load_font(void) { return sim_load_full_font(FONT_DIR, W); }

static void load_layout(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); return; }
    static char buf[16384];
    buf[fread(buf, 1, sizeof buf - 1, f)] = 0;
    fclose(f);
    int line;
    if (ui_layout_parse(buf, &m.layout, &line) != UI_LAYOUT_OK) {
        char b[160];
        const char *base = path;
        for (const char *c = path; *c; c++) if (*c == '/' || *c == '\\') base = c + 1;
        snprintf(b, sizeof b, TX(LAYOUT_ERROR), base, line);
        ui_banner(u, SIM_ID_LAYOUT, b, vt);
    }
}

/* The owner side of the recording actions (the rec and fs threads on the device), from the UI or from
 * rec events the simulator raises itself (USB, storage failure, save finished). */
static void apply(rec_actions_t a, uint32_t now)
{
    if (rp) sim_replay_actions(rp, &a, &m, u, now);
    else if (a.lap) {
        char b[32];
        snprintf(b, sizeof b, TX(LAP_BANNER), ++m.n_laps + 1);
        ui_banner(u, SIM_ID_LAP, b, now);
    }
    if (a.save) save_due = (now + 800) | 1;                        /* closing the FIT takes a moment; 0 = none */
    if (a.usb) { m.storage = UI_STO_USB; m.usb_saved_ride = save_due != 0 || a.save; }
    if (a.stopped) ui_storage_stopped(u, now);
    if (a.power_off) { printf("power off\n"); quit = true; }
}

static void rec_event(rec_event_t ev, uint32_t now)
{
    rec_actions_t a;
    if (rec_step(&rec, ev, &a)) apply(a, now);
}

static void owner(uint32_t now)
{
    apply(ui_take_rec_actions(u), now);
    if (ui_take_stop_nav(u)) { m.nav = UI_NAV_NONE; m.route_n = 0; m.turn_dist_m = NAN; }
    if (save_due && (int32_t)(now - save_due) >= 0) {
        rec_event(REC_EV_SAVED, now);                              /* save_due still set: a USB ride counts as saved */
        save_due = 0;
        ui_refresh(u);
    }
}

/* ---- headless helpers ---- */
static void advance(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 50) { vt += 50; ui_tick(u, vt); owner(vt); cues_tick(50); } }
static void press(ui_key_t k, uint32_t hold) { ui_key(u, k, true, vt); advance(hold); ui_key(u, k, false, vt); owner(vt); advance(100); }
static void tap(ui_key_t k) { press(k, 100); }
static bool shot(const char *dir, const char *name) { ui_map_settle(u); ui_refresh(u); lv_refr_now(disp); return save_png(dir, name); }
static bool light_shot(const char *dir, const char *name)
{
    static uint8_t rgb[SIM_LIGHT_MAX];
    int lw, lh;
    ui_map_settle(u);
    ui_refresh(u);
    lv_refr_now(disp);
    bool night = ui_is_night(u);
    sim_light_size(W, H, &lw, &lh);
    sim_light_render(edge, light_def.default_layout, night ? light_def.night_scale : 1, night, W, H, fb, rgb);
    return save_rgb(dir, name, rgb, lw, lh);
}
/* Advance until the left shoulder (logical 0..3) is at least this bright, at most 3 s. */
static void until_left(float v) { for (int i = 0; i < 60 && edge[1].v < v; i++) advance(50); }

/* The light edge in the situations of design/light.md §4 and §5, with the screen as it is then. */
static int light_shots(const char *dir)
{
    int bad = 0;
    m.storage = UI_STO_OK; m.battery_pct = 72;
    ui_refresh(u); advance(100);
    tap(UI_K1);                                                    /* close what is left on screen */
    while (ui_screen(u) != UI_SCR_RING) tap(UI_K1);
    if (rec.state == REC_IDLE) tap(UI_K4);
    while (ui_page(u) != 0) tap(UI_K3);
    m.nav = UI_NAV_NONE; m.turn_dist_m = NAN; m.val[UI_F_POWER_ZONE] = 4; m.val[UI_F_POWER] = 248;
    advance(3000);
    bad += !light_shot(dir, "30-light-power-z4");
    m.nav = UI_NAV_ACTIVE; m.turn_type = UI_TURN_LEFT; m.turn_dist_m = 45; strcpy(m.next_road, "科苑路");
    advance(500);
    until_left(0.9f);
    bad += !light_shot(dir, "31-light-turn-left");
    m.turn_dist_m = NAN; m.nav = UI_NAV_NONE;
    advance(1000);
    m.shift = 1;
    advance(250);
    bad += !light_shot(dir, "32-light-shift-up");
    advance(2500);
    m.shift = 0; m.radar = 2;
    advance(100);
    until_left(0.9f);
    bad += !light_shot(dir, "33-light-radar-fast");
    m.radar = 0; m.scheme = UI_SCHEME_NIGHT; m.clock_min = 19 * 60 + 48;
    advance(2000);
    bad += !light_shot(dir, "34-light-night");
    m.scheme = UI_SCHEME_AUTO; m.clock_min = 14 * 60 + 32;
    m.loc = UI_LOC_SEARCH;                                         /* status bar icons (ui.md §5) */
    if (vt / 1000 % 2) advance(1000);                              /* the searching icon's on phase */
    bad += !shot(dir, "28-status-searching");
    m.loc = UI_LOC_DR; m.dr_lost = true; m.sens[UI_SENS_HR] = UI_SENS_DISCONNECTED;
    ui_refresh(u); advance(6000);                                  /* past the 心率带已断开 banner */
    bad += !shot(dir, "29-status-lost-hr-off");
    return bad;
}

static int shots(const char *dir)
{
    int bad = 0;
    m.phone = UI_PHONE_DISCONNECTED; m.loc = UI_LOC_SEARCH;
    bad += !shot(dir, "01-boot");
    m.phone = UI_PHONE_CONNECTED; m.loc = UI_LOC_FIX;          /* before boot ends: no 手机已连接 banner */
    ui_boot_done(u, vt);
    tap(UI_K4);                                                    /* start recording */
    bad += !shot(dir, "02-data-4");
    /* side bar (ui.md §7): the route's difficulty for a light and a heavy rider, the heavy one halfway with the rest
     * replanned from the W'bal actually left, a car behind taking the bar, and back */
    uint8_t lv[UI_PLAN_N]; bool low[UI_PLAN_N];
    memcpy(lv, m.plan_level, sizeof lv); memcpy(low, m.plan_low, sizeof low);
    m.nav = UI_NAV_ACTIVE;
    sim_plan(&m, &sim_rider_light, 0, sim_rider_light.coach.wprime_j);
    bad += !shot(dir, "43-bar-light");
    sim_plan(&m, &sim_rider_heavy, 0, sim_rider_heavy.coach.wprime_j);
    bad += !shot(dir, "44-bar-heavy");
    sim_plan(&m, &sim_rider_heavy, 2900, 3000);
    bad += !shot(dir, "45-bar-heavy-halfway");
    m.scheme = UI_SCHEME_NIGHT; m.clock_min = 19 * 60 + 48;
    bad += !shot(dir, "46-bar-heavy-halfway-night");
    m.radar_on = true; m.radar = 1; m.radar_n = 1; m.radar_cars[0] = (ui_radar_car_t){ 1, 0, 80 };
    bad += !shot(dir, "47-bar-radar-night");
    m.scheme = UI_SCHEME_AUTO; m.clock_min = 14 * 60 + 32;
    bad += !shot(dir, "48-bar-radar");
    m.radar = 0; m.radar_n = 0;
    advance(3500);                                                 /* the last car gone 3 s: the route again */
    m.radar_on = false; m.nav = UI_NAV_NONE;
    sim_plan(&m, &sim_rider_light, 0, 0);
    memcpy(m.plan_level, lv, sizeof lv); memcpy(m.plan_low, low, sizeof low); m.plan_done = 0;
    tap(UI_K3);
    bad += !shot(dir, "03-data-8-day");
    m.scheme = UI_SCHEME_NIGHT; m.clock_min = 19 * 60 + 48;
    bad += !shot(dir, "04-data-8-night");
    m.scheme = UI_SCHEME_AUTO; m.clock_min = 14 * 60 + 32;
    tap(UI_K3);
    bad += !shot(dir, "20-data-6");
    m.scheme = UI_SCHEME_NIGHT; m.clock_min = 19 * 60 + 48;
    bad += !shot(dir, "27-data-6-night");
    /* a band at the top: the cells move down and get shorter, none under it (ui.md §11); 6, 8, 4 cells, both themes */
    m.nav = UI_NAV_ACTIVE; m.turn_type = UI_TURN_RIGHT; m.turn_dist_m = 300; strcpy(m.next_road, "科苑路");
    bad += !shot(dir, "36-data-6-turn-night");
    m.scheme = UI_SCHEME_AUTO; m.clock_min = 14 * 60 + 32;
    bad += !shot(dir, "35-data-6-turn");
    tap(UI_K2);
    bad += !shot(dir, "37-data-8-turn");
    m.scheme = UI_SCHEME_NIGHT; m.clock_min = 19 * 60 + 48;
    bad += !shot(dir, "38-data-8-turn-night");
    tap(UI_K2);
    bad += !shot(dir, "40-data-4-turn-night");
    m.scheme = UI_SCHEME_AUTO; m.clock_min = 14 * 60 + 32;
    bad += !shot(dir, "39-data-4-turn");
    m.nav = UI_NAV_NONE; m.turn_dist_m = NAN;
    tap(UI_K3); tap(UI_K3);
    advance(2500);                                                 /* the room the band left goes back to the cells */
    tap(UI_K3);                                                    /* map */
    static ui_map_frame_t frame;
    m.pos = (ui_pt_t){ sim_origin.lat + 0.0072, sim_origin.lon + 0.0003 };   /* ~800 m up 科苑路, next turn ahead */
    sim_paint_frame(&frame, (ui_pt_t){ m.pos.lat + 0.002, m.pos.lon }, 4);
    m.frame = &frame;
    m.heading_deg = 18;
    m.nav = UI_NAV_ACTIVE; m.turn_type = UI_TURN_RIGHT; m.turn_dist_m = 350; strcpy(m.next_road, "科苑路");
    m.val[UI_F_SPEED] = 28.4f;
    bad += !shot(dir, "05-map-gaode");
    m.phone = UI_PHONE_DISCONNECTED; m.map_src = UI_MAP_KEPT; m.nav = UI_NAV_SELF; m.turn_dist_m = 1200;
    sim_paint_frame(&frame, (ui_pt_t){ m.pos.lat - 0.012, m.pos.lon }, 4);  /* rode off the kept frame */
    m.map_cells[1] = UI_F_DIST_TO_TURN; m.val[UI_F_DIST_TO_TURN] = 1200; m.heading_deg = 0;
    ui_refresh(u); advance(6000);                                  /* the phone / sensor banner times out */
    bad += !shot(dir, "06-map-fallback");
    m.phone = UI_PHONE_CONNECTED; m.map_src = UI_MAP_OSM_VECTOR; m.nav = UI_NAV_ACTIVE; m.turn_dist_m = NAN;
    m.scheme = UI_SCHEME_NIGHT; m.clock_min = 19 * 60 + 48; m.map_cells[1] = UI_F_HR; m.val[UI_F_HR] = 148; m.heading_deg = 18;
    ui_pt_t kept_pos = m.pos;
    uint16_t kept_route = m.route_n;
    if (map_loaded) { m.pos = (ui_pt_t){ 22.1555, 113.5560 }; m.route_n = 0; }   /* Taipa, Macau: real .map data */
    ui_refresh(u); advance(6000);                                  /* the phone / sensor banner times out */
    bad += !shot(dir, "07-map-osm-night");
    if (map_loaded) {                                              /* day palette, heading up at 60 deg: labels upright */
        m.scheme = UI_SCHEME_DAY; m.heading_deg = 60; m.map_m_per_px = 2;
        bad += !shot(dir, "24-map-osm-day");
        m.map_m_per_px = 4;
    }
    m.pos = kept_pos; m.route_n = kept_route;
    m.scheme = UI_SCHEME_AUTO; m.clock_min = 14 * 60 + 32; m.map_src = UI_MAP_AMAP_SDK; m.val[UI_F_HR] = 152;
    sim_paint_frame(&frame, (ui_pt_t){ m.pos.lat + 0.002, m.pos.lon }, 4);
    m.turn_dist_m = 80; m.heading_deg = 0;
    bad += !shot(dir, "08-turn-card");
    m.scheme = UI_SCHEME_NIGHT; m.clock_min = 19 * 60 + 48;
    bad += !shot(dir, "25-turn-card-night");
    m.scheme = UI_SCHEME_AUTO; m.clock_min = 14 * 60 + 32;
    m.turn_dist_m = NAN; m.nav = UI_NAV_REROUTING; m.val[UI_F_SPEED] = 24.0f;
    m.pos = (ui_pt_t){ sim_origin.lat + 0.0072, sim_origin.lon + 0.0012 };   /* 120 m east of 科苑路 */
    m.map_cells[1] = UI_F_OFF_ROUTE_DIST; m.val[UI_F_OFF_ROUTE_DIST] = 120;
    bad += !shot(dir, "09-offroute");
    m.nav = UI_NAV_NONE; m.map_cells[1] = UI_F_DIST_TO_DEST; m.val[UI_F_SPEED] = 32.5f; m.val[UI_F_GRADE] = 8.2f;
    advance(2500);                                                 /* the rerouting banner's room goes */
    bad += !shot(dir, "49-map-zones");                             /* not navigating: time in zones on the side bar */
    tap(UI_K3);
    bad += !shot(dir, "10-climb");
    m.scheme = UI_SCHEME_NIGHT; m.clock_min = 19 * 60 + 48;
    bad += !shot(dir, "26-climb-night");
    m.scheme = UI_SCHEME_AUTO; m.clock_min = 14 * 60 + 32;
    m.nav = UI_NAV_ACTIVE; m.turn_dist_m = 300;
    bad += !shot(dir, "41-climb-turn");
    m.nav = UI_NAV_NONE; m.turn_dist_m = NAN;
    advance(2500);
    m.val[UI_F_GRADE] = 6.4f;
    tap(UI_K3);
    bad += !shot(dir, "11-laps");
    m.nav = UI_NAV_ACTIVE; m.turn_dist_m = 300; m.scheme = UI_SCHEME_NIGHT; m.clock_min = 19 * 60 + 48;
    bad += !shot(dir, "42-laps-turn-night");
    m.nav = UI_NAV_NONE; m.turn_dist_m = NAN; m.scheme = UI_SCHEME_AUTO; m.clock_min = 14 * 60 + 32;
    advance(2500);
    tap(UI_K1);
    bad += !shot(dir, "21-menu");
    tap(UI_K3); tap(UI_K3); tap(UI_K4);                            /* 传感器 */
    m.sens[UI_SENS_POWER] = UI_SENS_SEARCHING; m.val[UI_F_SPEED] = 28.4f;
    tap(UI_K3);
    ui_refresh(u); advance(6000);                                  /* the phone / sensor banner times out */
    bad += !shot(dir, "12-sensors");
    m.sens[UI_SENS_POWER] = UI_SENS_CONNECTED; m.val[UI_F_SPEED] = 32.5f;
    tap(UI_K1); tap(UI_K3); tap(UI_K3); tap(UI_K3); tap(UI_K4);   /* 设置 */
    tap(UI_K3); tap(UI_K3);
    bad += !shot(dir, "13-settings");
    tap(UI_K1); tap(UI_K1);                                        /* back to the ring */
    m.storage = UI_STO_USB; m.usb_saved_ride = true; m.charge = UI_CHG_CHARGING; m.battery_pct = 64;
    bad += !shot(dir, "14-usb");
    m.storage = UI_STO_OK; m.charge = UI_CHG_DISCHARGING; m.battery_pct = 9;
    advance(100);
    bad += !shot(dir, "15-low-battery");
    m.battery_pct = 3;
    advance(12000);
    bad += !shot(dir, "22-battery-3");
    m.battery_pct = 72;
    ui_refresh(u);                                                 /* the cards close: the queued 20 % banner shows */
    advance(6000);                                                 /* and times out */
    tap(UI_K3);                                                    /* laps -> data page 1 */
    ui_plugin_alert(u, 7, UI_ALERT_INFO, "补给提醒", "45 分钟了，吃一条能量胶", 5, vt);
    bad += !shot(dir, "16-alert-plugin");
    advance(6000);
    tap(UI_K4);
    bad += !shot(dir, "17-paused");
    tap(UI_K3);                                                    /* end: saved at once, then the summary */
    advance(1000);
    bad += !shot(dir, "18-end-ride");
    tap(UI_K4);
    tap(UI_K4);                                                    /* a new ride for the storage card */
    m.storage = UI_STO_FULL;                                       /* the disk fills up: ride stopped, card */
    rec_event(REC_EV_STORAGE_FAIL, vt);
    bad += !shot(dir, "23-storage-stopped");
    return bad + light_shots(dir);
}

/* The whole replay at full speed with snapshots; fails if the numbers do not move. */
static int replay_check(const char *dir)
{
    ui_boot_done(u, vt);
    int bad = 0;
    bool saw_off = false, saw_near = false, saw_fast = false, saw_shift[3] = { false };
    float d30 = NAN;
    for (int t = 1; sim_replay_run(rp, t, &m, &rec, u, vt); t++) {
        advance(1000);
        if (t == 30) { d30 = m.val[UI_F_DISTANCE]; bad += !shot(dir, "replay-030s-data"); }
        if (t == 31) { tap(UI_K3); tap(UI_K3); tap(UI_K3); }       /* map page */
        if (t == 120) bad += !shot(dir, "replay-120s-map") + !light_shot(dir, "replay-120s-light");
        if (!saw_off && (m.nav == UI_NAV_OFF_ROUTE || m.nav == UI_NAV_REROUTING)) { saw_off = true; bad += !shot(dir, "replay-offroute"); }
        /* radar bar, light edge and shift advice from the replayed Varia stream and crank data */
        if (!saw_near && m.radar == 1) { saw_near = true; bad += !shot(dir, "replay-radar-near") + !light_shot(dir, "replay-radar-near-light"); }
        if (!saw_fast && m.radar == 2) { saw_fast = true; until_left(0.5f); bad += !shot(dir, "replay-radar-fast") + !light_shot(dir, "replay-radar-fast-light"); }
        if (m.shift && m.shift < 3 && !saw_shift[m.shift] && !m.radar) {
            saw_shift[m.shift] = true;
            bad += !light_shot(dir, m.shift == 1 ? "replay-shift-harder-light" : "replay-shift-easier-light");
            printf("t=%3ds shift advice %s at %.0f rpm\n", t, m.shift == 1 ? "harder" : "easier", m.val[UI_F_CADENCE]);
        }
        if (t % 60 == 0)
            printf("t=%3ds rec=%d dist=%.2f km speed=%.1f km/h hr=%.0f power=%.0f alt=%.0f m laps=%d nav=%d turn=%.0f m\n",
                   t, rec.state, m.val[UI_F_DISTANCE], m.val[UI_F_SPEED], m.val[UI_F_HR], m.val[UI_F_POWER], m.val[UI_F_ALTITUDE],
                   m.n_laps, m.nav, m.turn_dist_m);
    }
    tap(UI_K3);                                                    /* no climb page without a route profile: laps */
    bad += !shot(dir, "replay-end-laps");
    printf("end: dist=%.2f km (at 30 s %.2f), laps=%d, ascent=%.0f m, off route seen=%d, radar near/fast=%d/%d, "
           "shift harder/easier=%d/%d\n", m.val[UI_F_DISTANCE], d30, m.n_laps, m.val[UI_F_ASCENT], saw_off, saw_near, saw_fast,
           saw_shift[1], saw_shift[2]);
    if (!(d30 > 0.05f) || !(m.val[UI_F_DISTANCE] > 4) || m.n_laps < 3 || !saw_off || isnan(m.val[UI_F_HR]) || !(m.val[UI_F_ASCENT] > 50) ||
        !saw_near || !saw_fast || !saw_shift[1] || !saw_shift[2]) {
        fprintf(stderr, "replay check failed\n");
        bad++;
    }
    return bad;
}

/* The tunnel ride along the simulated route: 3 km of tunnel from 700 m with three bends inside, wheel and cadence
 * sensors, a wheel 0.4 % smaller than the setting, 4 s of multipath at the exit. */
static int make_tunnel(const char *dir)
{
    static ride_truth_t tr;
    ride_spec_t s = { .path = { sim_route(), SIM_ROUTE_N }, .v = 8, .tunnel_from_m = 700, .tunnel_to_m = 3700, .reacq_s = 2,
                      .multipath_s = 4, .grade = 0.01, .gyro_bias = 0.003f, .circ_m = 2.096, .wheel = true, .cadence = true,
                      .imu_hz = 5, .end_s = 590 };
    return ride_write_dir(&s, dir, &tr);
}

/* The tunnel replay at full speed: the 定位 field must go to 航位推算 in the tunnel and back to 已定位 after it,
 * without DR_LOST (the route waives the distance limit). */
static int tunnel_check(const char *dir)
{
    ui_boot_done(u, vt);
    int bad = 0, dr_t = 0;
    bool back = false, lost = false;
    ui_loc_t was = m.loc;
    for (int t = 1; sim_replay_run(rp, t, &m, &rec, u, vt); t++) {
        advance(1000);
        if (t == 31) { tap(UI_K3); tap(UI_K3); tap(UI_K3); }       /* map page */
        if (m.loc != was)
            printf("t=%3ds location %d -> %d, accuracy %.0f m\n", t, was, m.loc, m.val[UI_F_GPS_ACCURACY]);
        if (m.loc == UI_LOC_DR && !dr_t) dr_t = t;
        if (dr_t && t == dr_t + 120) bad += !shot(dir, "replay-tunnel-dr");
        if (dr_t && !back && m.loc == UI_LOC_FIX) { back = true; bad += !shot(dir, "replay-tunnel-rejoined"); }
        lost |= m.dr_lost;
        was = m.loc;
    }
    printf("tunnel: dead reckoning from %d s, back to GNSS %d, DR_LOST %d\n", dr_t, back, lost);
    if (!dr_t || !back || lost) {
        fprintf(stderr, "tunnel check failed\n");
        bad++;
    }
    return bad;
}

#ifdef OPENRIDE_SDL
static int keyq[32], nkeyq;

static int on_event(void *ud, SDL_Event *e)
{
    if ((e->type != SDL_KEYDOWN && e->type != SDL_KEYUP) || e->key.repeat || nkeyq == 32) return 0;
    keyq[nkeyq++] = (e->type == SDL_KEYDOWN ? 1 : -1) * (int)e->key.keysym.sym;
    return 0;
}

static void debug_key(int sym, uint32_t now)
{
    static const uint8_t levels[] = { 72, 18, 9, 3 };
    static int lv;
    switch (sym) {
    case SDLK_n: m.scheme = (m.scheme + 1) % 3; break;
    case SDLK_u:
        if (m.storage == UI_STO_USB) m.storage = UI_STO_OK; else rec_event(REC_EV_USB, now);
        break;
    case SDLK_b: lv = (lv + 1) % 4; m.battery_pct = levels[lv]; break;
    case SDLK_p: m.phone = m.phone == UI_PHONE_CONNECTED ? UI_PHONE_DISCONNECTED : UI_PHONE_CONNECTED; break;
    case SDLK_f:
        if (m.storage != UI_STO_OK) { m.storage = UI_STO_OK; break; }
        m.storage = UI_STO_FAULT;
        rec_event(REC_EV_STORAGE_FAIL, now);
        break;
    case SDLK_m: ui_wake(u, now); break;
    case SDLK_r: m.radar = (m.radar + 1) % 3; break;
    case SDLK_g: m.shift = m.shift == 1 ? 2 : 1; break;
    case SDLK_a: ui_plugin_alert(u, 7, UI_ALERT_INFO, "补给提醒", "45 分钟了，吃一条能量胶", 5, now); break;
    default: return;
    }
    ui_refresh(u);
}

static int interactive(double speed)
{
    SDL_AddEventWatch(on_event, NULL);
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
        SDL_AudioSpec want = { .freq = AUDIO_RATE, .format = AUDIO_S16SYS, .channels = 1, .samples = 512 };
        audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
        if (audio_dev) SDL_PauseAudioDevice(audio_dev, 0);
    }
    int lww, lwh;
    sim_light_size(W, H, &lww, &lwh);
    SDL_Window *lw = SDL_CreateWindow("光边", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, lww, lwh, 0);
    SDL_Renderer *lr = lw ? SDL_CreateRenderer(lw, -1, 0) : NULL;
    SDL_Texture *lt = lr ? SDL_CreateTexture(lr, SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STREAMING, lww, lwh) : NULL;
    static uint8_t lrgb[SIM_LIGHT_MAX];
    uint32_t last_light = 0, last_tick = SDL_GetTicks();
    uint32_t t0 = SDL_GetTicks();
    bool booted = false;
    while (!quit) {
        uint32_t now = SDL_GetTicks();
        if (!booted && now - t0 > 1500) { ui_boot_done(u, now); booted = true; ui_refresh(u); }
        if (rp && booted) sim_replay_run(rp, (now - t0 - 1500) / 1000.0 * speed, &m, &rec, u, now);
        for (int i = 0; i < nkeyq; i++) {
            int sym = abs(keyq[i]);
            bool down = keyq[i] > 0;
            int k = sym == SDLK_ESCAPE || sym == SDLK_q ? UI_K1 : sym == SDLK_UP || sym == SDLK_w ? UI_K2
                  : sym == SDLK_DOWN || sym == SDLK_s ? UI_K3 : sym == SDLK_RETURN || sym == SDLK_SPACE ? UI_K4
                  : sym == SDLK_LEFT || sym == SDLK_x ? UI_K5 : -1;
            if (k >= 0) ui_key(u, (ui_key_t)k, down, now);
            else if (down) debug_key(sym, now);
        }
        nkeyq = 0;
        ui_tick(u, now);
        owner(now);
        vt = now;
        cues_tick(now - last_tick);
        last_tick = now;
        if (lt && now - last_light >= 50) {                         /* the screen itself is the LVGL window */
            last_light = now;
            bool night = ui_is_night(u);
            sim_light_render(edge, light_def.default_layout, night ? light_def.night_scale : 1, night, W, H, NULL, lrgb);
            SDL_UpdateTexture(lt, NULL, lrgb, lww * 3);
            SDL_RenderCopy(lr, lt, NULL, NULL);
            SDL_RenderPresent(lr);
        }
        lv_timer_handler();
        SDL_Delay(10);
    }
    return 0;
}
#endif

int main(int argc, char **argv)
{
    const char *shots_dir = NULL, *replay = NULL, *layout = NULL, *make = NULL, *mirror = NULL, *tunnel_dir = NULL;
    const char *map_path = SIM_MAP_FILE;
    bool headless = false, tunnel = false;
    double speed = 1;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--shots") && i + 1 < argc) shots_dir = argv[++i];
        else if (!strcmp(argv[i], "--replay") && i + 1 < argc) replay = argv[++i];
        else if (!strcmp(argv[i], "--layout") && i + 1 < argc) layout = argv[++i];
        else if (!strcmp(argv[i], "--map") && i + 1 < argc) map_path = argv[++i];
        else if (!strcmp(argv[i], "--make-replay") && i + 1 < argc) make = argv[++i];
        else if (!strcmp(argv[i], "--mirror") && i + 1 < argc) mirror = argv[++i];
        else if (!strcmp(argv[i], "--speed") && i + 1 < argc) speed = atof(argv[++i]);
        else if (!strcmp(argv[i], "--make-tunnel") && i + 1 < argc) tunnel_dir = argv[++i];
        else if (!strcmp(argv[i], "--tunnel")) tunnel = true;
        else if (!strcmp(argv[i], "--headless")) headless = true;
        else if (!strcmp(argv[i], "--size") && i + 1 < argc && sscanf(argv[++i], "%dx%d", &W, &H) == 2 &&
                 ((W == 240 && H == 320) || (W == 320 && H == 480))) {}
        else { fprintf(stderr, "usage: see the comment at the top of firmware/sim/main.c\n"); return 2; }
    }
    if (make) { mkdir(make); return sim_write_replay(make) == 0 ? 0 : 1; }
    if (tunnel_dir) { mkdir(tunnel_dir); return make_tunnel(tunnel_dir) == 0 ? 0 : 1; }
    headless |= shots_dir != NULL;
    lv_init();
    if (!load_font()) return 1;
    if (headless) {
        lv_tick_set_cb(vtick);
        disp = lv_display_create(W, H);
        lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
        lv_display_set_buffers(disp, fb, NULL, (uint32_t)(W * H * 2), LV_DISPLAY_RENDER_MODE_DIRECT);
        lv_display_set_flush_cb(disp, flush);
    } else {
#ifdef OPENRIDE_SDL
        disp = lv_sdl_window_create(W, H);
        lv_sdl_window_set_zoom(disp, W == 240 ? 2 : 1.5f);
        lv_sdl_window_set_title(disp, "openride");
#endif
    }
    sim_fixture(&m);
    rec_init(&rec);
    light_init(&light);
    cue_init(&cues);
    audio_init(&audio);
    voice_rx_reset(&vrx);
    u = ui_create(disp, &m, &rec);
    if ((map_loaded = sim_map_open(map_path, &m))) ui_set_map_vec(u, sim_map_draw, NULL);
    else fprintf(stderr, "no OSM map at %s: the OSM map page shows the placeholder\n", map_path);
    if (replay) {
        if (!(rp = sim_replay_open(replay))) return 1;
        /* replay starts from a clean ride: no mockup numbers */
        for (int i = 0; i < UI_F_COUNT; i++) m.val[i] = NAN;
        memset(m.stale_mask, 0, sizeof m.stale_mask);
        m.n_laps = 0; m.climb_count = 0;
        ui_layout_default(&m.layout);
        m.nav = UI_NAV_ACTIVE;
    }
    if (layout) load_layout(layout);
    ui_refresh(u);
    if (headless) {
        if (!shots_dir) { fprintf(stderr, "--headless needs --shots DIR\n"); return 2; }
        mkdir(shots_dir);
        char path[512];
        if (mirror) {
            mkdir(mirror);
            snprintf(path, sizeof path, "%s/stream.bin", mirror);
            if (!(mirror_out = fopen(path, "wb"))) { fprintf(stderr, "cannot write %s\n", path); return 1; }
        }
        int bad = !rp ? shots(shots_dir) : tunnel ? tunnel_check(shots_dir) : replay_check(shots_dir);
        if (mirror_out) {
            fclose(mirror_out);
            snprintf(path, sizeof path, "%s/screen.rgb565", mirror);
            FILE *f = fopen(path, "wb");
            bad |= !f || fwrite(fb, (size_t)(W * H * 2), 1, f) != 1;
            if (f) fclose(f);
        }
        return bad ? 1 : 0;
    }
#ifdef OPENRIDE_SDL
    return interactive(speed);
#else
    return 0;
#endif
}
