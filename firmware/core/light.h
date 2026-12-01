/* Light edge engine, design/light.md: the animations of light-animations.json (compiled into light_table.c by
 * tools/gen_light.py), the per-frame arbitration of §4, the output chain of §6 and the safety checks of §9.
 * Pure logic: light_step advances the clock and returns the logical frame, light_output turns it into PWM
 * values for the LED driver. The light thread is the only caller (FIRMWARE §3.2). */
#ifndef OPENRIDE_LIGHT_H
#define OPENRIDE_LIGHT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "light_table.h"

/* Colour code: palette entry (night swaps it), literal #RRGGBB, or a hue in degrees (full saturation; two hues
 * interpolate by hue, past 360 for rainbows). */
#define LIGHT_COL_PAL(i) (0x1000000 | (i))
#define LIGHT_COL_HUE(h) (0x2000000 | (h))

typedef struct { int32_t k; int8_t p; } light_v_t;            /* literal k, or params[p] when p >= 0 */
typedef struct { int32_t t; bool pct; light_v_t col, v; uint8_t ease; } light_key_t;   /* pct: t in permille of the period */
typedef struct {
    const uint16_t *groups;                                    /* bitmask of logical positions per group, in flow order */
    uint8_t n_groups;
    light_v_t s0, s1;                                          /* slice [s0, s1) of the groups */
    uint16_t delay, stagger;
    const light_key_t *keys;
    uint8_t n_keys;
} light_track_t;
typedef struct { const char *name; uint32_t mask; int32_t v[LIGHT_NP]; } light_preset_t;
typedef struct {
    const char *id, *name;
    uint8_t layer, rank;
    bool loop;
    uint8_t preempt;
    light_v_t period, repeat;
    uint16_t ttl;                                              /* longest wait before a one-shot starts; a loop is a
                                                                * state and waits until it is stopped */
    int8_t next, next_ambient;                                 /* -1: none */
    const light_track_t *tracks;
    uint8_t n_tracks;
    int32_t defaults[LIGHT_NP];
    uint32_t has;                                              /* bit per parameter the animation declares */
    const light_preset_t *presets;
    uint8_t n_presets;
} light_anim_t;
typedef struct { uint8_t n; uint8_t channel_ma; uint16_t map[LIGHT_MAX_PHYS]; } light_layout_t;
typedef struct {
    uint32_t palette[LIGHT_NC], night_palette[LIGHT_NC];
    float night_scale, gamma, ambient_min, ambient_max;
    uint16_t als_blank_ms, crossfade_ms, data_crossfade_ms;
    float focus_dim;
    uint8_t layer_prio[LIGHT_NLAYER], layer_single_loop[LIGHT_NLAYER];
    uint8_t zone_of[LIGHT_NL];
    uint8_t max_flashes_per_s;
    float flash_on, flash_rearm;
    uint16_t no_red_blue_ms;
    uint8_t plugin_zones;
    uint16_t plugin_max_once_ms, plugin_min_loop_ms;
    float plugin_max_v;
    uint8_t plugin_max_tracks, plugin_max_keys;
    light_layout_t layouts[LIGHT_NLAYOUT];                     /* by LED count, fewest first */
    uint8_t default_layout;
    float soft_sigma, soft_leak, soft_seam;                    /* the preview's soft-light model (light.md §11) */
} light_def_t;

extern const light_anim_t light_anims[LIGHT_N_ALL];
extern const light_def_t light_def;

typedef struct { float r, g, b, v; } light_px_t;               /* colour 0..255, brightness 0..1 */
typedef struct { int32_t v[LIGHT_NP]; } light_params_t;

typedef enum { LIGHT_WAIT, LIGHT_RUN, LIGHT_SUSP, LIGHT_SUSP_FOLLOW, LIGHT_BASE } light_item_state_t;
typedef struct {
    int16_t anim;                                              /* -1: free slot */
    light_params_t p;
    light_item_state_t state;
    bool started;
    uint32_t local_ms, wait_ms, seq;
} light_item_t;

#define LIGHT_MAX_ITEMS 12
typedef struct {
    light_item_t it[LIGHT_MAX_ITEMS];
    uint32_t seq, now_ms;
    bool night;
    light_px_t shown[LIGHT_NL];
    light_px_t snap[LIGHT_NL];                                 /* crossfade start */
    bool fading;
    uint32_t fade_start, fade_ms;
    int16_t last_run[LIGHT_MAX_ITEMS];
    uint8_t n_last_run;
    uint32_t last_sig;
} light_t;

void light_init(light_t *l);
/* Defaults of the animation, overlaid with the named preset (NULL or unknown: defaults only). */
light_params_t light_params(int anim, const char *preset);
/* §4 rule 5: a running loop with the same id only takes the new parameters; a one-shot starts over.
 * A loop in a single-loop layer (data, ambient, system) replaces the other loop of its layer. */
void light_trigger(light_t *l, int anim, const light_params_t *p);
void light_stop(light_t *l, int anim);
bool light_active(const light_t *l, int anim);                 /* queued, running or suspended */
void light_set_night(light_t *l, bool night);                  /* palette swap; the 0.3 scale is in light_output */
/* Advance by dt_ms and compose the logical frame (arbitration, data/ambient base, crossfade). Returns false when
 * everything is dark and nothing is queued: the thread can stop the 50 Hz tick and put the driver to sleep. */
bool light_step(light_t *l, uint32_t dt_ms, light_px_t out[LIGHT_NL]);
/* The top running animation, -1 when none (data and ambient do not count). */
int light_top(const light_t *l);

/* Logical frame -> physical LEDs of `layout` (mean of the covered positions, colour weighted by brightness), times
 * ambient (clamped to the json range) and night scale, gamma -> 8-bit PWM per channel. */
void light_output(const light_px_t f[LIGHT_NL], int layout, float ambient, bool night, uint8_t rgb[][3]);
/* The physical LEDs before scaling and gamma (for the simulator's soft-light picture). */
void light_phys(const light_px_t f[LIGHT_NL], int layout, light_px_t out[LIGHT_MAX_PHYS]);

/* Safety checks of §9 on every layout and preset, sampled every 5 ms. Returns a bitmask of LIGHT_BAD_*, 0 = ok. */
enum {
    LIGHT_BAD_FLASH = 1,        /* more than max_flashes_per_s in 1 s on one LED */
    LIGHT_BAD_RED_BLUE = 2,     /* red and blue flashes closer than no_red_blue_ms */
    LIGHT_BAD_ZONE = 4,         /* plugin: outside the centre zone */
    LIGHT_BAD_LONG = 8,         /* plugin: one-shot longer than allowed */
    LIGHT_BAD_FAST_LOOP = 16,   /* plugin: loop period too short */
    LIGHT_BAD_BRIGHT = 32,      /* plugin: brightness over max_v */
    LIGHT_BAD_SIZE = 64,        /* plugin: too many tracks or keys */
    LIGHT_BAD_LAYER = 128,      /* plugin: layer is not plugin */
};
unsigned light_validate(const light_anim_t *a, bool plugin);

/* Shared with light_validate and the simulator's renderer: one animation at local time t into f (max per LED). */
void light_render(const light_anim_t *a, const light_params_t *p, bool night, uint32_t t_ms, light_px_t f[LIGHT_NL],
                  uint16_t only_mask);
uint32_t light_total_ms(const light_anim_t *a, const light_params_t *p);   /* UINT32_MAX for loops */
uint8_t light_zones(const light_anim_t *a, const light_params_t *p);       /* bit per zone used */

#endif
