/* OSM vector map on the device (MAPFORMAT §5 to §7, §10): style file, rendering a Mapsforge .map into a north-up
 * RGB565 canvas, and road geometry for fusion's map matching. Pure logic: no hardware, runs on a PC. */
#ifndef OPENRIDE_MAP_VEC_H
#define OPENRIDE_MAP_VEC_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "geo.h"
#include "map_file.h"

/* ---- style (MAPFORMAT §5) ---------------------------------------------------------------------------- */

#define MAP_STYLE_VERSION 1
#define MAP_STYLE_RULES 96
#define MAP_STYLE_COLORS 32
#define MAP_STYLE_CONDS 4      /* AND-ed conditions per rule */
#define MAP_STYLE_ALTS 512     /* key=value alternatives in all rules */
#define MAP_STYLE_STOPS 4
#define MAP_STYLE_POOL 4096

typedef enum { MAP_R_AREA, MAP_R_LINE, MAP_R_LABEL, MAP_R_CAPTION } map_rule_kind_t;
typedef enum { MAP_T_NAME, MAP_T_REF, MAP_T_NAME_REF, MAP_T_HOUSE } map_text_t;

typedef struct { uint16_t key, val; } map_alt_t;           /* offsets into pool; val "*" = any value */
typedef struct { uint16_t first, n; bool neg; } map_cond_t; /* any alternative matches; neg: none may */

typedef struct {
    uint8_t kind;              /* map_rule_kind_t */
    uint8_t elem;              /* 0 POIs and ways, 1 POIs, 2 ways */
    uint8_t closed;            /* 0 any, 1 closed ways only, 2 open ways only */
    uint8_t n_cond;
    map_cond_t cond[MAP_STYLE_CONDS];
    uint8_t zmin, zmax;        /* inclusive */
    uint8_t color, halo, dot;  /* palette index; 0xFF = none */
    uint8_t n_width;
    float wz[MAP_STYLE_STOPS], wv[MAP_STYLE_STOPS];   /* width stops: zoom, px */
    uint8_t n_dash, dash[4];
    uint8_t text;              /* map_text_t */
    uint8_t priority;          /* 0..100, larger placed first */
    uint8_t dot_r;
    uint16_t spacing;          /* px between repeats of one road name */
    uint16_t line;             /* line in the style file, for errors */
} map_rule_t;

typedef struct {
    char name[32];
    uint8_t n_colors;
    char color_key[MAP_STYLE_COLORS][16];   /* "" for colours written as #RRGGBB in a rule */
    uint16_t day[MAP_STYLE_COLORS], night[MAP_STYLE_COLORS];   /* RGB565 */
    uint8_t bg, sea;           /* palette index of "bg" (land, required) and "sea" (optional, else bg) */
    uint16_t n_rules;
    map_rule_t rule[MAP_STYLE_RULES];
    uint16_t n_alt;
    map_alt_t alt[MAP_STYLE_ALTS];
    uint16_t pool_len;
    char pool[MAP_STYLE_POOL];
} map_style_t;

/* Parses a style file. 0 on success; otherwise the 1-based line of the first error, with a message in err. */
int map_style_parse(map_style_t *st, const char *text, size_t len, char *err, size_t err_len);
/* The built-in style, used when /styles/default.style is missing or does not parse. */
extern const char map_style_default_text[];
void map_style_default(map_style_t *st);

/* A style bound to one file's tag tables: which tag ids satisfy which rule conditions. Rebuilt when the file or
 * the style changes. */
typedef struct {
    const map_file_t *f;
    const map_style_t *st;
    uint16_t n_cond, cond_bytes;
    uint8_t *poi_bits, *way_bits;   /* [tag id][cond_bytes] */
} map_bind_t;

size_t map_bind_mem(const map_file_t *f, const map_style_t *st);
int map_bind(map_bind_t *b, const map_file_t *f, const map_style_t *st, void *mem, size_t mem_len);

/* ---- rendering (MAPFORMAT §6, §7) ------------------------------------------------------------------------ */

typedef struct { uint16_t *px; int w, h, stride; } map_canvas_t;   /* RGB565, same layout as hal_img_t */

/* One glyph as 8-bit coverage. ox, oy: top-left of the bitmap from the pen on the baseline (y down). */
typedef struct { const uint8_t *a8; int w, h, stride, ox, oy, adv; } map_glyph_t;
typedef bool (*map_glyph_fn)(void *ctx, uint32_t cp, map_glyph_t *g);
typedef struct { map_glyph_fn glyph; void *ctx; int ascent, descent; } map_font_t;

typedef struct {
    double lat, lon;           /* canvas centre */
    float m_per_px;
    float rot_deg;             /* the canvas will be shown turned by -rot_deg (heading up): labels come out upright */
    bool night;
    const char *lang;          /* name language, NULL = OSM name= */
    uint32_t gen;              /* view code (MAPFORMAT §8.3) */
} map_view_t;

/* Called after each tile read; false abandons the render with MAP_E_STALE. */
typedef bool (*map_still_current_fn)(void *ctx, uint32_t gen);

typedef struct {
    float zoom;                /* display zoom */
    uint8_t query_zoom, base_zoom;
    uint32_t tiles, tiles_bad;
    uint32_t pois, ways, kept, points;
    uint32_t labels;
    size_t mem_used;
    double t_read_ms, t_draw_ms, t_label_ms;   /* filled only when a clock is set with map_vec_set_clock */
} map_stats_t;

/* Work memory: tile_len bytes of it hold one raw tile at a time, the rest the decoded features of the canvas. */
typedef struct { void *mem; size_t len, tile_len; } map_work_t;

int map_vec_render(const map_bind_t *b, const map_view_t *v, const map_font_t *font, map_still_current_fn cur,
                   void *cur_ctx, const map_work_t *work, map_canvas_t *out, map_stats_t *stats);
/* Draws the labels of the last complete render (same work memory, same view code) straight onto the screen,
 * upright for v->rot_deg, with the canvas centre at (ax, ay) on the screen: for a UI that turns the canvas each
 * frame and wants sharp labels without a redraw. The render then needs font NULL. MAP_E_STALE when the work
 * memory holds no finished render for v->gen. */
int map_vec_labels(const map_work_t *work, const map_view_t *v, const map_font_t *font, map_canvas_t *screen, float ax,
                   float ay);
/* Optional millisecond clock for the timing fields of map_stats_t (host benchmarks). */
void map_vec_set_clock(double (*now_ms)(void));

/* Display zoom for a resolution at a latitude (256-px tiles, the zoom Mapsforge styles use). */
float map_vec_zoom(double lat, float m_per_px);

/* ---- roads for fusion (FIRMWARE §7.2) ---------------------------------------------------------------- */

#define MAP_ROADS_PTS 1024
#define MAP_ROADS_MAX 8        /* same as FUSION_ROADS_MAX */
#define MAP_ROADS_SLOTS 4      /* raw tiles kept between calls: DR asks every second around nearly the same spot */

typedef struct {
    map_file_t f;              /* the caller's file with reads routed through the tile cache */
    const map_file_t *src;
    uint8_t *mem, *decode;     /* slots of slot_len bytes, then decode room for map_tile_read */
    size_t slot_len, decode_len;
    struct { uint64_t off; uint32_t len, age; } slot[MAP_ROADS_SLOTS];
    struct { uint64_t off; uint8_t b[10]; } idx[16];   /* tile index entries */
    uint32_t clock;
    uint32_t reads;            /* reads that reached the file, for tests */
    size_t n_pts;
    geo_pt_t pts[MAP_ROADS_PTS];
} map_roads_t;

/* mem: 6 x the largest tile of the top sub-file (4 cached, 2 to decode); a city z14 tile is tens of KB. */
void map_roads_init(map_roads_t *r, const map_file_t *f, void *mem, size_t mem_len);
/* fusion_roads_fn: highway ways within radius_m of near, nearest first; the polylines stay valid until the next
 * call. Only the part of each way within 3 x radius_m is returned. */
size_t map_roads_near(void *ctx, geo_pt_t near, float radius_m, route_t *out, size_t max);

#endif
