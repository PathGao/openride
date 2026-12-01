/* Host timing of decoding and rendering one canvas of a .map (MAPFORMAT §7.5).
 *   map_bench FILE LAT LON [CANVAS_PX]
 * Prints per-zoom times averaged over repeats; the file is read through stdio, so after the first round it comes
 * from the OS cache: the numbers are CPU time, not storage time. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "map_vec.h"

static double ms(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static int file_read(void *ctx, uint64_t off, void *buf, uint32_t len)
{
#ifdef _WIN32
    if (_fseeki64(ctx, (long long)off, SEEK_SET)) return -1;
#else
    if (fseeko(ctx, (off_t)off, SEEK_SET)) return -1;
#endif
    return fread(buf, 1, len, ctx) == len ? 0 : -1;
}

/* Glyphs of a 16 px CJK font in size only: placement and blitting cost without a real font. */
static uint8_t box[16 * 16];
static bool glyph(void *ctx, uint32_t cp, map_glyph_t *g)
{
    int w = cp < 128 ? 8 : 16;
    *g = (map_glyph_t){ box, w - 1, 15, 16, 0, -13, w };
    return true;
}

typedef struct { unsigned n; } cnt_t;
static bool count(void *ctx, const map_tile_t *t, const map_elem_t *e) { ((cnt_t *)ctx)->n++; return true; }

static uint8_t hdr[1 << 17], bind_mem[1 << 17];
static uint8_t work[16 << 20];
static uint16_t px[720 * 720];

int main(int argc, char **argv)
{
    if (argc < 4) { fprintf(stderr, "usage: map_bench FILE LAT LON [CANVAS_PX]\n"); return 2; }
    FILE *fp = fopen(argv[1], "rb");
    if (!fp) { perror(argv[1]); return 1; }
    fseek(fp, 0, SEEK_END);
    long long size = ftell(fp);
    double lat = atof(argv[2]), lon = atof(argv[3]);
    int cw = argc > 4 ? atoi(argv[4]) : 512;
    if (cw < 64 || cw > 720) cw = 512;
    memset(box, 200, sizeof box);
    static map_file_t f;
    int e = map_file_open(&f, file_read, fp, (uint64_t)size, hdr, sizeof hdr);
    if (e) { fprintf(stderr, "open: %d\n", e); return 1; }
    static map_style_t st;
    map_style_default(&st);
    map_bind_t b;
    double t = ms();
    map_bind(&b, &f, &st, bind_mem, sizeof bind_mem);
    printf("%s: %lld bytes, v%u, %u+%u tags, bind %.2f ms, canvas %dx%d\n", argv[1], size, f.version, f.n_poi_tags,
           f.n_way_tags, ms() - t, cw, cw);
    /* raw tile sizes per sub-file, from the index: what one read from the data disk costs */
    for (int i = 0; i < f.n_sub; i++) {
        const map_sub_t *sb = &f.sub[i];
        uint32_t cols = sb->tx1 - sb->tx0 + 1;
        uint64_t n = (uint64_t)cols * (sb->ty1 - sb->ty0 + 1), max = 0, used = 0, sum = 0;
        for (uint64_t k = 0; k < n; k++) {
            uint64_t off, len;
            bool water;
            map_tile_index(&f, sb, sb->tx0 + (uint32_t)(k % cols), sb->ty0 + (uint32_t)(k / cols), &off, &len, &water);
            if (len > max) max = len;
            if (len) { used++; sum += len; }
        }
        printf("sub-file z%d..%d base %d: %llu tiles, %llu with data, mean %llu B, max %llu B\n", sb->zmin, sb->zmax, sb->base,
               (unsigned long long)n, (unsigned long long)used, (unsigned long long)(used ? sum / used : 0), (unsigned long long)max);
    }
    map_vec_set_clock(ms);
    map_font_t font = { glyph, NULL, 13, 3 };
    map_work_t w = { work, sizeof work, 4 << 20 };
    map_canvas_t c = { px, cw, cw, cw };
    printf("m/px  zoom tiles  ways   kept  points labels  decode   read+proj  draw   labels  total  mem\n");
    float mpps[] = { 0.5f, 1, 2, 4, 8, 16, 32 };
    for (int i = 0; i < 7; i++) {
        map_view_t v = { lat, lon, mpps[i], 0, false, NULL, 1 };
        map_stats_t s, sum = { 0 };
        const int reps = 5;
        double dec = 0;
        for (int r = 0; r < reps; r++) {
            map_vec_render(&b, &v, &font, NULL, NULL, &w, &c, &s);
            sum.t_read_ms += s.t_read_ms; sum.t_draw_ms += s.t_draw_ms; sum.t_label_ms += s.t_label_ms;
            /* decoding alone: the same tiles, visitors that only count */
            const map_sub_t *sub = map_file_sub(&f, s.query_zoom);
            double k = 6378137.0 * 0.0174532925 * cos(lat * 0.0174532925) / mpps[i];
            uint32_t tx0 = map_lon_to_tx(lon - cw / 2.0 / k, sub->base), tx1 = map_lon_to_tx(lon + cw / 2.0 / k, sub->base);
            uint32_t ty0 = map_lat_to_ty(lat + cw / 2.0 / k * cos(lat * 0.0174532925), sub->base);
            uint32_t ty1 = map_lat_to_ty(lat - cw / 2.0 / k * cos(lat * 0.0174532925), sub->base);
            cnt_t cnt = { 0 };
            map_visit_t vis = { NULL, count, count, &cnt };
            double t0 = ms();
            for (uint32_t y = ty0; y <= ty1; y++)
                for (uint32_t x = tx0; x <= tx1; x++) map_tile_read(&f, sub, x, y, s.query_zoom, &vis, work, 4 << 20);
            dec += ms() - t0;
        }
        printf("%5.1f %5.1f %5u %6u %6u %7u %6u %7.1f %9.1f %7.1f %7.1f %6.1f %4zuK\n", mpps[i], s.zoom, s.tiles,
               s.ways, s.kept, s.points, s.labels, dec / reps, sum.t_read_ms / reps, sum.t_draw_ms / reps,
               sum.t_label_ms / reps, (sum.t_read_ms + sum.t_draw_ms + sum.t_label_ms) / reps, s.mem_used / 1024);
    }
    fclose(fp);
    return 0;
}
