/* OSM vector map in the simulator: a Mapsforge .map from disk rendered by core/map_vec into the map page's canvas,
 * with the UI's full Chinese table for labels (the device does the same through the fs queue and PSRAM). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "lvgl.h"
#include "map_vec.h"
#include "sim.h"
#include "ui_internal.h"

typedef struct {
    FILE *fp;
    map_file_t f;
    map_style_t st;
    map_bind_t b;
    const ui_model_t *m;
    uint8_t hdr[1 << 17], bind[1 << 17];
    uint8_t *work;
    lv_draw_buf_t *glyph_buf;
    uint32_t gen;
} sim_map_t;

#ifndef SIM_MAP_WORK_MIB
#define SIM_MAP_WORK_MIB 12  /* WebAssembly also builds this file. */
#endif
#define WORK_LEN ((size_t)SIM_MAP_WORK_MIB << 20)
#define TILE_LEN (3u << 20)   /* the largest base-10 tile of a province file is about 2 MB (MAPFORMAT §7.4) */

static sim_map_t *sm;

static int file_read(void *ctx, uint64_t off, void *buf, uint32_t len)
{
#ifdef _WIN32
    if (_fseeki64(ctx, (long long)off, SEEK_SET)) return -1;
#else
    if (fseeko(ctx, (off_t)off, SEEK_SET)) return -1;
#endif
    return fread(buf, 1, len, ctx) == len ? 0 : -1;
}

/* Glyphs of the UI's full Chinese table (16, 21 or 32 px) as 8-bit coverage; characters outside it show as □ (ui.md §14.3). */
static bool glyph(void *ctx, uint32_t cp, map_glyph_t *g)
{
    sim_map_t *s = ctx;
    lv_font_glyph_dsc_t d;
    if (!lv_font_get_glyph_dsc(ui_f.cn16, &d, cp, 0) && !lv_font_get_glyph_dsc(ui_f.cn16, &d, 0x25A1, 0)) return false;
    *g = (map_glyph_t){ NULL, d.box_w, d.box_h, 0, d.ofs_x, -(d.ofs_y + d.box_h), d.adv_w };
    if (!d.box_w || !d.box_h) { g->w = g->h = 0; return true; }
    /* LVGL returns the draw buffer it filled: plain fonts at the A8 stride, compressed ones packed at box_w */
    const lv_draw_buf_t *db = lv_font_get_glyph_bitmap(&d, s->glyph_buf);
    if (!db) return false;
    const lv_font_fmt_txt_dsc_t *fd = d.resolved_font->dsc;
    g->a8 = db->data;
    g->stride = fd->bitmap_format == LV_FONT_FMT_TXT_PLAIN ? (int)lv_draw_buf_width_to_stride(d.box_w, LV_COLOR_FORMAT_A8) : d.box_w;
    return true;
}

bool sim_map_open(const char *path, const ui_model_t *m)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    sm = calloc(1, sizeof *sm);
    sm->fp = fp;
    sm->m = m;
    sm->work = malloc(WORK_LEN);
    sm->glyph_buf = lv_draw_buf_create(64, 64, LV_COLOR_FORMAT_A8, LV_STRIDE_AUTO);
    fseek(fp, 0, SEEK_END);
    long long size = ftell(fp);
    int e = map_file_open(&sm->f, file_read, fp, (uint64_t)size, sm->hdr, sizeof sm->hdr);
    if (!e) {
        map_style_default(&sm->st);
        e = map_bind(&sm->b, &sm->f, &sm->st, sm->bind, sizeof sm->bind);
    }
    if (e) { fprintf(stderr, "%s: map error %d\n", path, e); fclose(fp); free(sm->work); free(sm); sm = NULL; return false; }
    return true;
}

bool sim_map_draw(void *ctx, ui_pt_t center, float m_per_px, float up_deg, hal_img_t *canvas)
{
    (void)ctx;
    if (!sm || !map_file_covers(&sm->f, center.lat, center.lon)) return false;
    const ui_model_t *m = sm->m;
    map_view_t v = { center.lat, center.lon, m_per_px, up_deg,
                     m->scheme == UI_SCHEME_NIGHT || (m->scheme == UI_SCHEME_AUTO && m->night_now), NULL, ++sm->gen };
    map_font_t font = { glyph, sm, ui_f.cn16->line_height - ui_f.cn16->base_line, ui_f.cn16->base_line };
    map_work_t w = { sm->work, WORK_LEN, TILE_LEN };
    map_canvas_t c = { canvas->px, canvas->w, canvas->h, canvas->stride };
    int result = map_vec_render(&sm->b, &v, &font, NULL, NULL, &w, &c, NULL);
    if (result != MAP_OK) fprintf(stderr, "OSM render failed (%d), workspace %d MiB\n", result, SIM_MAP_WORK_MIB);
    return result == MAP_OK;
}
