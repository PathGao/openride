/* Renders a Mapsforge .map into a north-up canvas (MAPFORMAT §7), and serves road geometry to fusion.
 * Floats on the per-point path: the Cortex-M33 FPU is single precision, doubles only run per tile. */
#include "map_vec.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI                       /* not in strict ISO C */
#define M_PI 3.14159265358979323846
#endif

#define EARTH_R 6378137.0
#define DEG (M_PI / 180.0)
#define MAX_HITS 16            /* rules one element can match */
#define CELL 4                 /* label collision grid, px */
#define NAME_REPEAT 2          /* the same label text at most this often on one canvas */

static double (*clock_ms)(void);
void map_vec_set_clock(double (*now_ms)(void)) { clock_ms = now_ms; }
static double now(void) { return clock_ms ? clock_ms() : 0; }

float map_vec_zoom(double lat, float m_per_px)
{
    return (float)log2(2 * M_PI * EARTH_R * cos(lat * DEG) / (256.0 * m_per_px));
}

/* ---- arena ------------------------------------------------------------------------------------------- */

typedef struct { uint8_t *lo, *hi; bool full; } arena_t;   /* data grows up from lo, features down from hi */

static void *alloc(arena_t *a, size_t n)
{
    uint8_t *p = (uint8_t *)(((uintptr_t)a->lo + 7) & ~(uintptr_t)7);
    if (p + n > a->hi || a->full) { a->full = true; return NULL; }
    a->lo = p + n;
    return p;
}

/* ---- features ---------------------------------------------------------------------------------------- */

typedef struct {
    float *pts;                /* x, y on the canvas */
    uint32_t *ring_len;
    uint32_t n_rings, n_pts;
    float bx0, by0, bx1, by1;
    float lx, ly;              /* label point; NaN = none */
    const char *name, *ref, *house;
    uint8_t *hits, n_hits;     /* rule indices, ascending */
    uint8_t layer;
    bool poi, closed;
} feat_t;

typedef struct {
    const map_bind_t *b;
    const map_view_t *v;
    arena_t a;
    feat_t *feats;             /* feats[-1], feats[-2]... below a.hi */
    uint32_t n_feats;
    int zq, w, h;
    double cx, cy;             /* canvas centre in px */
    double kx;                 /* px per degree of longitude */
    double ky;                 /* px per mercator unit (radians) */
    double yc;                 /* mercator y of the centre */
    uint16_t *cond_base;       /* first condition index of each rule */
    uint32_t n_hits;           /* rule hits of the kept features: room for the draw list is kept free for them */
    bool dropped;              /* features dropped for lack of memory */
    uint32_t ptx, pty;         /* tile of the projection below */
    bool pset;
    float x0, fkx, y0, d0, a1, a2;
    map_stats_t *stats;
} rs_t;

static double merc_y(double lat) { return log(tan(M_PI / 4 + lat * DEG / 2)); }

static bool cond_hit(const map_bind_t *b, const uint8_t *bits, const map_elem_t *e, uint16_t c)
{
    for (int i = 0; i < e->n_tags; i++)
        if (bits[(size_t)e->tag[i] * b->cond_bytes + c / 8] & (1u << (c % 8))) return true;
    return false;
}

static int match(rs_t *s, const map_elem_t *e, bool poi, bool closed, uint8_t *hits)
{
    const map_style_t *st = s->b->st;
    const uint8_t *bits = poi ? s->b->poi_bits : s->b->way_bits;
    int n = 0;
    for (int i = 0; i < st->n_rules && n < MAX_HITS; i++) {
        const map_rule_t *r = &st->rule[i];
        if (s->zq < r->zmin || s->zq > r->zmax) continue;
        if ((r->elem == 1 && !poi) || (r->elem == 2 && poi)) continue;
        if (!poi && ((r->closed == 1 && !closed) || (r->closed == 2 && closed))) continue;
        if (poi && (r->kind == MAP_R_AREA || r->kind == MAP_R_LINE || r->kind == MAP_R_LABEL)) continue;
        bool ok = true;
        for (int c = 0; c < r->n_cond && ok; c++) ok = cond_hit(s->b, bits, e, (uint16_t)(s->cond_base[i] + c)) != r->cond[c].neg;
        if (ok) hits[n++] = (uint8_t)i;
    }
    return n;
}

static const char *dup(arena_t *a, const char *str)
{
    if (!str) return NULL;
    size_t n = strlen(str) + 1;
    char *p = alloc(a, n);
    if (p) memcpy(p, str, n);
    return p;
}

/* Keeps an element that some rule draws: points on the canvas, culled when off it, thinned to ~0.7 px. */
static bool keep(rs_t *s, const map_tile_t *t, const map_elem_t *e, bool poi)
{
    uint32_t total = 0;
    for (uint32_t i = 0; i < e->n_rings; i++) total += e->ring_len[i];
    bool closed = !poi && e->ring_len[0] > 2 &&
                  e->pts[0] == e->pts[(e->ring_len[0] - 1) * 2] && e->pts[1] == e->pts[(e->ring_len[0] - 1) * 2 + 1];
    if (!poi && e->n_rings > 1) closed = true;
    uint8_t hits[MAX_HITS];
    int nh = match(s, e, poi, closed, hits);
    if (!nh) return true;
    arena_t save = s->a;
    if (t->tx != s->ptx || t->ty != s->pty || !s->pset) {
        /* tile-local projection, once per tile: x is linear in longitude, mercator y a second-order expansion
         * round the tile's middle latitude */
        double latm = map_ty_to_lat(t->ty + 0.5, t->zoom), secm = 1 / cos(latm * DEG);
        s->x0 = (float)(s->cx + (t->tile_lon - s->v->lon) * s->kx);
        s->fkx = (float)(s->kx * 1e-6);
        s->y0 = (float)(s->cy - (merc_y(latm) - s->yc) * s->ky);
        s->d0 = (float)((t->tile_lat - latm) * DEG);
        s->a1 = (float)(secm * s->ky);
        s->a2 = (float)(0.5 * secm * tan(latm * DEG) * s->ky);
        s->ptx = t->tx; s->pty = t->ty; s->pset = true;
    }
    float x0 = s->x0, fkx = s->fkx, y0 = s->y0, d0 = s->d0, dk = (float)(1e-6 * DEG), a1 = s->a1, a2 = s->a2;
/* Clamped to +-1e6 px (1000 km at 1 m/px): a corrupt node far off must not overflow the int pixel loops. */
#define LIM(v) fminf(fmaxf((v), -1e6f), 1e6f)
#define PX(i) LIM(x0 + e->pts[(i) * 2 + 1] * fkx)
#define PY(i) LIM(y0 - ((d0 + e->pts[(i) * 2] * dk) * a1 + (d0 + e->pts[(i) * 2] * dk) * (d0 + e->pts[(i) * 2] * dk) * a2))
    float *pts = alloc(&s->a, (size_t)total * 2 * sizeof(float));
    uint32_t *rl = alloc(&s->a, (size_t)e->n_rings * sizeof(uint32_t));
    if (!pts || !rl) goto drop;
    float bx0 = INFINITY, by0 = INFINITY, bx1 = -INFINITY, by1 = -INFINITY;
    uint32_t n = 0, src = 0, nr = 0;
    for (uint32_t r = 0; r < e->n_rings; r++) {
        uint32_t start = n;
        for (uint32_t j = 0; j < e->ring_len[r]; j++, src++) {
            float x = PX(src), y = PY(src);
            bool last = j + 1 == e->ring_len[r];
            if (n > start && !last && fabsf(x - pts[n * 2 - 2]) < 0.7f && fabsf(y - pts[n * 2 - 1]) < 0.7f) continue;
            pts[n * 2] = x; pts[n * 2 + 1] = y; n++;
            if (x < bx0) bx0 = x;
            if (x > bx1) bx1 = x;
            if (y < by0) by0 = y;
            if (y > by1) by1 = y;
        }
        if (n - start >= (poi ? 1u : 2u)) rl[nr++] = n - start; else n = start;
    }
    const float m = 64;
    if (!nr || bx1 < -m || by1 < -m || bx0 > s->w + m || by0 > s->h + m) { s->a = save; return true; }
    feat_t *f = (feat_t *)(void *)s->a.hi - 1;
    if ((uint8_t *)f < s->a.lo) goto drop;
    s->a.hi = (uint8_t *)f;
    memset(f, 0, sizeof *f);
    f->pts = pts; f->ring_len = rl; f->n_rings = nr; f->n_pts = n;
    f->bx0 = bx0; f->by0 = by0; f->bx1 = bx1; f->by1 = by1;
    f->poi = poi; f->closed = closed; f->layer = e->layer;
    f->lx = f->ly = NAN;
    if (poi) { f->lx = pts[0]; f->ly = pts[1]; }
    else if (e->has_label) {
        f->lx = LIM(PX(0) + e->label_dlon * fkx);
        float d = d0 + (float)((int64_t)e->pts[0] + e->label_dlat) * dk;
        f->ly = LIM(y0 - (d * a1 + d * d * a2));
    } else if (closed) { f->lx = (bx0 + bx1) / 2; f->ly = (by0 + by1) / 2; }
#undef PX
#undef PY
#undef LIM
    f->hits = alloc(&s->a, (size_t)nh);
    if (!f->hits) goto drop;
    memcpy(f->hits, hits, (size_t)nh);
    f->n_hits = (uint8_t)nh;
    f->name = dup(&s->a, e->name);
    f->ref = dup(&s->a, e->ref);
    f->house = dup(&s->a, e->house);
    if (s->a.full || (size_t)(s->a.hi - s->a.lo) < (s->n_hits + nh + 1) * sizeof(uint64_t)) goto drop;
    s->n_hits += nh;
    s->n_feats++;
    s->stats->kept++;
    s->stats->points += n;
    return true;
drop:   /* out of memory: forget this feature and the rest of the tile, keep what is already in */
    s->a = save;
    s->dropped = true;
    return false;
}

static bool on_poi(void *ctx, const map_tile_t *t, const map_elem_t *e)
{
    rs_t *s = ctx;
    s->stats->pois++;
    return keep(s, t, e, true);
}

static bool on_way(void *ctx, const map_tile_t *t, const map_elem_t *e)
{
    rs_t *s = ctx;
    s->stats->ways++;
    return keep(s, t, e, false);
}

/* ---- raster ------------------------------------------------------------------------------------------ */

static uint16_t blend(uint16_t d, uint16_t c, unsigned a)   /* a: 0..255 */
{
    if (a >= 255) return c;
    if (!a) return d;
    unsigned r = ((d >> 11) * (255 - a) + (c >> 11) * a) / 255;
    unsigned g = (((d >> 5) & 63) * (255 - a) + ((c >> 5) & 63) * a) / 255;
    unsigned b = ((d & 31) * (255 - a) + (c & 31) * a) / 255;
    return (uint16_t)(r << 11 | g << 5 | b);
}

static void hspan(map_canvas_t *c, int y, float xa, float xb, uint16_t col)
{
    if (y < 0 || y >= c->h) return;
    int x0 = (int)ceilf(xa - 0.5f), x1 = (int)ceilf(xb - 0.5f);   /* pixel centres in [xa, xb) */
    if (x0 < 0) x0 = 0;
    if (x1 > c->w) x1 = c->w;
    uint16_t *row = c->px + (size_t)y * c->stride;
    for (int x = x0; x < x1; x++) row[x] = col;
}

typedef struct { float x0, y0, x1, y1; } edge_t;   /* y0 < y1 */

static int cmp_edge(const void *a, const void *b)
{
    float d = ((const edge_t *)a)->y0 - ((const edge_t *)b)->y0;
    return d < 0 ? -1 : d > 0;
}

/* Even-odd scanline fill, sampled at pixel centres. xs: room for n floats. */
static void fill_edges(map_canvas_t *c, edge_t *e, int n, float *xs, uint16_t col)
{
    if (!n) return;
    qsort(e, (size_t)n, sizeof *e, cmp_edge);
    float ymax = -INFINITY;
    for (int i = 0; i < n; i++) if (e[i].y1 > ymax) ymax = e[i].y1;
    int ya = (int)ceilf(e[0].y0 - 0.5f), yb = (int)ceilf(ymax - 0.5f);
    if (ya < 0) ya = 0;
    if (yb > c->h) yb = c->h;
    int first = 0;
    for (int y = ya; y < yb; y++) {
        float yc = y + 0.5f;
        while (first < n && e[first].y1 <= yc) first++;
        int k = 0;
        for (int i = first; i < n && e[i].y0 <= yc; i++) {
            if (e[i].y1 <= yc) continue;
            float t = (yc - e[i].y0) / (e[i].y1 - e[i].y0);
            float x = e[i].x0 + t * (e[i].x1 - e[i].x0);
            int j = k++;
            while (j > 0 && xs[j - 1] > x) { xs[j] = xs[j - 1]; j--; }   /* insertion sort: few crossings per row */
            xs[j] = x;
        }
        for (int i = 0; i + 1 < k; i += 2) hspan(c, y, xs[i], xs[i + 1], col);
    }
}

static int add_edge(edge_t *e, int n, float xa, float ya, float xb, float yb)
{
    if (ya == yb) return n;
    if (ya < yb) e[n] = (edge_t){ xa, ya, xb, yb }; else e[n] = (edge_t){ xb, yb, xa, ya };
    return n + 1;
}

static void disc(map_canvas_t *c, float x, float y, float r, uint16_t col)
{
    int ya = (int)ceilf(y - r - 0.5f), yb = (int)ceilf(y + r - 0.5f);
    for (int yy = ya; yy < yb; yy++) {
        float dy = yy + 0.5f - y, h = r * r - dy * dy;
        if (h <= 0) continue;
        h = sqrtf(h);
        hspan(c, yy, x - h, x + h, col);
    }
}

static void plot(map_canvas_t *c, int x, int y, uint16_t col)
{
    if (x >= 0 && y >= 0 && x < c->w && y < c->h) c->px[(size_t)y * c->stride + x] = col;
}

static void segment(map_canvas_t *c, float xa, float ya, float xb, float yb, float w, uint16_t col)
{
    float minx = fminf(xa, xb), maxx = fmaxf(xa, xb), miny = fminf(ya, yb), maxy = fmaxf(ya, yb);
    if (maxx < -w || maxy < -w || minx > c->w + w || miny > c->h + w) return;
    float dx = xb - xa, dy = yb - ya, len = sqrtf(dx * dx + dy * dy);
    if (len < 1e-3f) return;
    if (w < 1.3f) {                                  /* hairline: one pixel per step along the major axis */
        float t0 = 0, t1 = 1, pq[4][2] = { { -dx, xa }, { dx, c->w - xa }, { -dy, ya }, { dy, c->h - ya } };
        for (int i = 0; i < 4; i++) {                /* Liang-Barsky clip to the canvas */
            if (pq[i][0] == 0) { if (pq[i][1] < 0) return; continue; }
            float t = pq[i][1] / pq[i][0];
            if (pq[i][0] < 0) { if (t > t0) t0 = t; } else if (t < t1) t1 = t;
        }
        if (t0 > t1) return;
        xa += dx * t0; ya += dy * t0; dx *= t1 - t0; dy *= t1 - t0;
        int n = (int)ceilf(fmaxf(fabsf(dx), fabsf(dy)));
        if (!n) n = 1;
        for (int i = 0; i <= n; i++) plot(c, (int)floorf(xa + dx * i / n), (int)floorf(ya + dy * i / n), col);
        return;
    }
    float nx = -dy / len * w / 2, ny = dx / len * w / 2;
    edge_t e[4];
    float xs[4];
    int k = 0;
    k = add_edge(e, k, xa + nx, ya + ny, xb + nx, yb + ny);
    k = add_edge(e, k, xb + nx, yb + ny, xb - nx, yb - ny);
    k = add_edge(e, k, xb - nx, yb - ny, xa - nx, ya - ny);
    k = add_edge(e, k, xa - nx, ya - ny, xa + nx, ya + ny);
    fill_edges(c, e, k, xs, col);
}

static float width_at(const map_rule_t *r, float z)
{
    if (r->n_width == 1 || z <= r->wz[0]) return r->wv[0];
    for (int i = 1; i < r->n_width; i++)
        if (z < r->wz[i]) return r->wv[i - 1] + (r->wv[i] - r->wv[i - 1]) * (z - r->wz[i - 1]) / (r->wz[i] - r->wz[i - 1]);
    return r->wv[r->n_width - 1];
}

static void draw_line(map_canvas_t *c, const feat_t *f, const map_rule_t *r, float w, uint16_t col)
{
    const float *p = f->pts;
    for (uint32_t k = 0; k < f->n_rings; p += f->ring_len[k] * 2, k++) {
        uint32_t n = f->ring_len[k];
        if (!r->n_dash) {
            for (uint32_t i = 0; i + 1 < n; i++) segment(c, p[i * 2], p[i * 2 + 1], p[i * 2 + 2], p[i * 2 + 3], w, col);
            if (w >= 2)
                for (uint32_t i = 0; i < n; i++) disc(c, p[i * 2], p[i * 2 + 1], w / 2, col);   /* round joins and caps */
            continue;
        }
        int di = 0;
        float left = r->dash[0];
        for (uint32_t i = 0; i + 1 < n; i++) {
            float xa = p[i * 2], ya = p[i * 2 + 1], dx = p[i * 2 + 2] - xa, dy = p[i * 2 + 3] - ya;
            float len = sqrtf(dx * dx + dy * dy), t = 0;
            while (t < len) {
                float step = fminf(left, len - t);
                if (!(di & 1)) segment(c, xa + dx * t / len, ya + dy * t / len, xa + dx * (t + step) / len, ya + dy * (t + step) / len, w, col);
                t += step;
                left -= step;
                if (left <= 0) { di = (di + 1) % r->n_dash; left = r->dash[di]; }
            }
        }
    }
}

static void draw_area(map_canvas_t *c, arena_t *a, const feat_t *f, uint16_t col)
{
    if (f->bx1 < 0 || f->by1 < 0 || f->bx0 >= c->w || f->by0 >= c->h) return;
    arena_t save = *a;
    edge_t *e = alloc(a, (size_t)f->n_pts * sizeof *e);
    float *xs = alloc(a, (size_t)f->n_pts * sizeof *xs);
    if (!e || !xs) { *a = save; return; }
    int k = 0;
    const float *p = f->pts;
    for (uint32_t r = 0; r < f->n_rings; p += f->ring_len[r] * 2, r++) {
        uint32_t n = f->ring_len[r];
        for (uint32_t i = 0; i < n; i++) {
            uint32_t j = (i + 1) % n;   /* clipped rings may come open: close them */
            k = add_edge(e, k, p[i * 2], p[i * 2 + 1], p[j * 2], p[j * 2 + 1]);
        }
    }
    fill_edges(c, e, k, xs, col);
    *a = save;
}

/* ---- labels (MAPFORMAT §6.2, §7.3) ------------------------------------------------------------------------- */

/* Labels are placed in the label frame: the screen's orientation, origin at the canvas centre. They are drawn either
 * into the canvas (turned back by the heading, so they come out upright once the UI turns the canvas) or straight
 * onto the screen after the UI turned the canvas (sharp, no second resampling). */
typedef struct {
    map_canvas_t *c;           /* drawing target */
    const map_font_t *font;
    float ccx, ccy;            /* canvas centre: origin of the feature coordinates */
    float cs, sn;              /* canvas -> frame: x' = x cs + y sn, y' = -x sn + y cs */
    bool screen;               /* target is the screen: frame + (tx, ty); else the canvas: turned back */
    float tx, ty;              /* where the frame origin is in the target */
    float radius;              /* canvas target: labels stay inside this circle so any rotation keeps them on it */
    int gw;                    /* grid cells per side */
    uint8_t *grid;
    uint32_t names[64];        /* hashes of placed texts, with counts */
    uint8_t name_n[64];
} lab_t;

static uint32_t utf8_next(const char **s)
{
    const uint8_t *p = (const uint8_t *)*s;
    uint32_t c = *p++;
    int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (n) c &= 0x3F >> n;
    while (n-- && (*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 0x3F);
    *s = (const char *)p;
    return c;
}

static uint32_t hash(const char *s) { uint32_t h = 2166136261u; while (*s) h = (h ^ (uint8_t)*s++) * 16777619u; return h; }

static bool name_room(lab_t *l, uint32_t h, bool take)
{
    for (int i = 0; i < 64; i++) {
        uint32_t k = (h + (uint32_t)i) & 63;
        if (!l->name_n[k]) { if (take) { l->names[k] = h; l->name_n[k] = 1; } return true; }
        if (l->names[k] == h) { if (l->name_n[k] >= NAME_REPEAT) return false; if (take) l->name_n[k]++; return true; }
    }
    return false;
}

/* Box in the label frame, centred coordinates. */
static bool box_free(const lab_t *l, float x0, float y0, float x1, float y1, bool mark)
{
    if (l->screen) {
        if (x0 + l->tx < 0 || y0 + l->ty < 0 || x1 + l->tx > l->c->w || y1 + l->ty > l->c->h) return false;
    } else {
        float r2 = l->radius * l->radius;
        if (x0 * x0 + y0 * y0 > r2 || x1 * x1 + y0 * y0 > r2 || x0 * x0 + y1 * y1 > r2 || x1 * x1 + y1 * y1 > r2) return false;
    }
    int half = l->gw / 2;
    int ca = (int)floorf(x0 / CELL) + half, cb = (int)floorf(x1 / CELL) + half;
    int ra = (int)floorf(y0 / CELL) + half, rb = (int)floorf(y1 / CELL) + half;
    if (ca < 0 || ra < 0 || cb >= l->gw || rb >= l->gw) return false;
    for (int r = ra; r <= rb; r++)
        for (int c = ca; c <= cb; c++) {
            size_t i = (size_t)r * l->gw + c;
            if (mark) l->grid[i / 8] |= (uint8_t)(1u << (i % 8));
            else if (l->grid[i / 8] & (1u << (i % 8))) return false;
        }
    return true;
}

/* Draws one glyph whose top-left in the label frame is (gx, gy), upright in that frame; halo or text pass. */
static void glyph_draw(lab_t *l, const map_glyph_t *g, float gx, float gy, uint16_t col, bool halo)
{
    map_canvas_t *c = l->c;
    float hw = l->tx, hh = l->ty, cs = l->screen ? 1 : l->cs, sn = l->screen ? 0 : l->sn;
    float bx[2] = { gx - 1, gx + g->w + 1 }, by[2] = { gy - 1, gy + g->h + 1 };
    float mnx = INFINITY, mny = INFINITY, mxx = -INFINITY, mxy = -INFINITY;
    for (int i = 0; i < 4; i++) {
        float x = bx[i & 1], y = by[i >> 1];
        float u = x * cs - y * sn + hw, v = x * sn + y * cs + hh;   /* frame -> target */
        mnx = fminf(mnx, u); mxx = fmaxf(mxx, u); mny = fminf(mny, v); mxy = fmaxf(mxy, v);
    }
    int x0 = (int)floorf(mnx), x1 = (int)ceilf(mxx), y0 = (int)floorf(mny), y1 = (int)ceilf(mxy);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > c->w) x1 = c->w;
    if (y1 > c->h) y1 = c->h;
    for (int py = y0; py < y1; py++)
        for (int px = x0; px < x1; px++) {
            float rx = px + 0.5f - hw, ry = py + 0.5f - hh;
            float u = rx * cs + ry * sn - gx, v = -rx * sn + ry * cs - gy;
            int iu = (int)floorf(u), iv = (int)floorf(v);
            unsigned a = 0;
            for (int dy = halo ? -1 : 0; dy <= (halo ? 1 : 0); dy++)
                for (int dx = halo ? -1 : 0; dx <= (halo ? 1 : 0); dx++) {
                    int su = iu + dx, sv = iv + dy;
                    if (su < 0 || sv < 0 || su >= g->w || sv >= g->h) continue;
                    unsigned s = g->a8[(size_t)sv * g->stride + su];
                    if (s > a) a = s;
                }
            if (a) { uint16_t *d = &c->px[(size_t)py * c->stride + px]; *d = blend(*d, col, a); }
        }
}

#define LABEL_CHARS 48
typedef struct { uint32_t cp[LABEL_CHARS]; int adv[LABEL_CHARS]; int n, width; } text_t;

static bool shape(const map_font_t *font, const char *s, text_t *t)
{
    t->n = t->width = 0;
    while (*s && t->n < LABEL_CHARS) {
        uint32_t cp = utf8_next(&s);
        map_glyph_t g;
        if (!font->glyph(font->ctx, cp, &g)) g.adv = 0;
        t->cp[t->n] = cp;
        t->adv[t->n] = g.adv;
        t->width += g.adv;
        t->n++;
    }
    return t->n > 0 && t->width > 0 && !*s;
}

/* Pens of the placed characters: centres in the label frame. */
typedef struct { float x[LABEL_CHARS], y[LABEL_CHARS]; } pens_t;

static void text_draw(lab_t *l, const text_t *t, const pens_t *p, uint16_t col, uint16_t halo, bool has_halo)
{
    const map_font_t *f = l->font;
    float hgt = (float)(f->ascent + f->descent);
    for (int pass = has_halo ? 0 : 1; pass < 2; pass++)
        for (int i = 0; i < t->n; i++) {
            map_glyph_t g;
            if (!f->glyph(f->ctx, t->cp[i], &g) || !g.w || !g.h) continue;
            float pen = p->x[i] - t->adv[i] / 2.0f, base = p->y[i] - hgt / 2 + f->ascent;
            float gx = pen + g.ox, gy = base + g.oy;
            gx = roundf(gx);   /* whole pixels in the label frame: sharp at 0 deg, identical at every 90 deg */
            gy = roundf(gy);
            glyph_draw(l, &g, gx, gy, pass ? col : halo, !pass);
        }
}

static void label_text(const feat_t *f, const map_rule_t *r, char *out, size_t cap)
{
    out[0] = 0;
    const char *a = r->text == MAP_T_REF ? f->ref : r->text == MAP_T_HOUSE ? f->house : f->name;
    if (a) strncat(out, a, cap - 1);
    if (r->text == MAP_T_NAME_REF && f->ref) {
        if (out[0]) strncat(out, " ", cap - strlen(out) - 1);
        strncat(out, f->ref, cap - strlen(out) - 1);
    }
}

static void to_frame(const lab_t *l, float x, float y, float *ox, float *oy)
{
    x -= l->ccx;
    y -= l->ccy;
    *ox = x * l->cs + y * l->sn;
    *oy = -x * l->sn + y * l->cs;
}

static bool place_point(lab_t *l, const feat_t *f, const map_rule_t *r, const text_t *t, const map_style_t *st, bool night,
                        bool has_text)
{
    float px, py;
    to_frame(l, f->lx, f->ly, &px, &py);
    float hgt = (float)(l->font->ascent + l->font->descent), dr = r->dot != 0xFF ? r->dot_r : 0;
    pens_t pen;
    static const float off[4][2] = { { 1, 0 }, { -1, 0 }, { 0, -1 }, { 0, 1 } };
    int tries = has_text ? (dr ? 4 : 1) : 0;
    bool placed = false;
    for (int k = 0; k < tries && !placed; k++) {
        float cx = px, cy = py;
        if (dr) { cx += off[k][0] * (dr + 2 + t->width / 2.0f); cy += off[k][1] * (dr + 1 + hgt / 2); }
        float x0 = cx - t->width / 2.0f - 1, y0 = cy - hgt / 2 - 1, x1 = cx + t->width / 2.0f + 1, y1 = cy + hgt / 2 + 1;
        if (!box_free(l, x0, y0, x1, y1, false)) continue;
        if (dr && !box_free(l, px - dr, py - dr, px + dr, py + dr, false)) continue;
        box_free(l, x0, y0, x1, y1, true);
        float x = cx - t->width / 2.0f;
        for (int i = 0; i < t->n; i++) { pen.x[i] = x + t->adv[i] / 2.0f; pen.y[i] = cy; x += t->adv[i]; }
        placed = true;
    }
    if (!placed && !(dr && !has_text)) return false;
    if (dr) {
        if (!placed && !box_free(l, px - dr, py - dr, px + dr, py + dr, false)) return false;
        box_free(l, px - dr, py - dr, px + dr, py + dr, true);
        const uint16_t *pal = night ? st->night : st->day;
        float dx = l->screen ? px + l->tx : f->lx, dy = l->screen ? py + l->ty : f->ly;
        disc(l->c, dx, dy, dr + 1, pal[r->halo != 0xFF ? r->halo : st->bg]);
        disc(l->c, dx, dy, dr, pal[r->dot]);
    }
    if (placed) {
        const uint16_t *pal = night ? st->night : st->day;
        text_draw(l, t, &pen, pal[r->color], r->halo != 0xFF ? pal[r->halo] : 0, r->halo != 0xFF);
    }
    return true;
}

/* Upright characters along a way, reading left to right (top to bottom on near-vertical roads). */
static bool place_line(lab_t *l, arena_t *a, const feat_t *f, const map_rule_t *r, const text_t *t, const map_style_t *st,
                       bool night, int *budget)
{
    uint32_t n = f->ring_len[0];
    if (n < 2) return false;
    arena_t save = *a;
    float *x = alloc(a, n * sizeof(float)), *y = alloc(a, n * sizeof(float)), *cum = alloc(a, n * sizeof(float));
    if (!x || !y || !cum) { *a = save; return false; }
    for (uint32_t i = 0; i < n; i++) {
        to_frame(l, f->pts[i * 2], f->pts[i * 2 + 1], &x[i], &y[i]);
        cum[i] = i ? cum[i - 1] + hypotf(x[i] - x[i - 1], y[i] - y[i - 1]) : 0;
    }
    float L = cum[n - 1], hgt = (float)(l->font->ascent + l->font->descent);
    bool any = false;
    float step = t->width * 1.42f + r->spacing;
    int placed_here = 0;
    for (int k = 0; k < 9 && placed_here < 2 && *budget > 0; k++) {
        float mid = L / 2 + ((k + 1) / 2) * step * ((k & 1) ? 1 : -1);
        /* stretch the spacing by the window's direction so upright boxes of neighbours do not overlap */
        float span = (float)t->width, sx = 0, sy = 0;
        for (int it = 0; it < 2; it++) {
            float s0 = mid - span / 2, s1 = mid + span / 2;
            if (s0 < 0 || s1 > L) { span = -1; break; }
            uint32_t i0 = 0, i1 = 0;
            while (i0 + 1 < n && cum[i0 + 1] < s0) i0++;
            while (i1 + 1 < n && cum[i1 + 1] < s1) i1++;
            float ta = (s0 - cum[i0]) / fmaxf(cum[i0 + 1] - cum[i0], 1e-3f), tb = (s1 - cum[i1]) / fmaxf(cum[i1 + 1] - cum[i1], 1e-3f);
            sx = (x[i1] + (x[i1 + 1] - x[i1]) * tb) - (x[i0] + (x[i0 + 1] - x[i0]) * ta);
            sy = (y[i1] + (y[i1 + 1] - y[i1]) * tb) - (y[i0] + (y[i0 + 1] - y[i0]) * ta);
            float d = hypotf(sx, sy);
            if (d < 1) { span = -1; break; }
            float stretch = 1 / fmaxf(fabsf(sx) / d, fabsf(sy) / d);
            span = t->width * stretch;
        }
        if (span < 0) continue;
        bool flip = fabsf(sx) >= 0.2f * fabsf(sy) ? sx < 0 : sy < 0;
        float s0 = mid - span / 2, f_ = span / t->width;
        if (s0 < 0 || s0 + span > L) continue;
        pens_t pen;
        bool ok = true;
        float acc = 0, px = 0, py = 0, pdx = 0, pdy = 0;
        uint32_t seg = 0;
        for (int i = 0; i < t->n && ok; i++) {
            int ci = flip ? t->n - 1 - i : i;   /* walking the way backwards when it runs right to left */
            float s = s0 + (acc + t->adv[ci] / 2.0f) * f_;
            acc += t->adv[ci];
            while (seg + 1 < n - 1 && cum[seg + 1] < s) seg++;
            float u = (s - cum[seg]) / fmaxf(cum[seg + 1] - cum[seg], 1e-3f);
            float cx = x[seg] + (x[seg + 1] - x[seg]) * u, cy = y[seg] + (y[seg + 1] - y[seg]) * u;
            if (i) {
                float dx = cx - px, dy = cy - py;
                if (i > 1 && (dx * pdx + dy * pdy) < 0.7071f * hypotf(dx, dy) * hypotf(pdx, pdy)) ok = false;   /* > 45 deg */
                pdx = dx; pdy = dy;
            }
            px = cx; py = cy;
            pen.x[ci] = cx; pen.y[ci] = cy;
        }
        if (!ok) continue;
        for (int i = 0; i < t->n && ok; i++)
            ok = box_free(l, pen.x[i] - t->adv[i] / 2.0f, pen.y[i] - hgt / 2, pen.x[i] + t->adv[i] / 2.0f, pen.y[i] + hgt / 2, false);
        if (!ok) continue;
        for (int i = 0; i < t->n; i++)
            box_free(l, pen.x[i] - t->adv[i] / 2.0f - 1, pen.y[i] - hgt / 2 - 1, pen.x[i] + t->adv[i] / 2.0f + 1, pen.y[i] + hgt / 2 + 1, true);
        const uint16_t *pal = night ? st->night : st->day;
        text_draw(l, t, &pen, pal[r->color], r->halo != 0xFF ? pal[r->halo] : 0, r->halo != 0xFF);
        any = true;
        placed_here++;
        (*budget)--;
    }
    *a = save;
    return any;
}

typedef struct { uint8_t prio; uint8_t rule; uint32_t feat; } cand_t;

static int cmp_cand(const void *a, const void *b)
{
    const cand_t *x = a, *y = b;
    if (x->prio != y->prio) return y->prio - x->prio;
    return x->feat < y->feat ? -1 : x->feat > y->feat;
}

static void labels(rs_t *s, map_canvas_t *c, const map_font_t *font, bool screen, float tx, float ty)
{
    const map_style_t *st = s->b->st;
    arena_t save = s->a;
    uint32_t nc = 0;
    for (uint32_t i = 0; i < s->n_feats; i++) {
        const feat_t *f = &s->feats[-(int64_t)i - 1];
        for (int h = 0; h < f->n_hits; h++) nc += st->rule[f->hits[h]].kind >= MAP_R_LABEL;
    }
    lab_t l;
    memset(&l, 0, sizeof l);
    l.c = c;
    l.font = font;
    l.ccx = s->w / 2.0f;
    l.ccy = s->h / 2.0f;
    l.screen = screen;
    l.tx = screen ? tx : l.ccx;
    l.ty = screen ? ty : l.ccy;
    float rad = s->v->rot_deg * (float)DEG;
    l.cs = cosf(rad);
    l.sn = sinf(rad);
    l.radius = (s->w < s->h ? s->w : s->h) / 2.0f - 2;
    float ext = l.radius;
    if (screen) ext = fmaxf(fmaxf(tx, c->w - tx), fmaxf(ty, c->h - ty));
    l.gw = (int)ceilf(ext * 2 / CELL) + 2;
    l.grid = alloc(&s->a, ((size_t)l.gw * l.gw + 7) / 8);
    cand_t *cd = alloc(&s->a, (nc ? nc : 1) * sizeof *cd);
    if (!l.grid || !cd) { s->a = save; return; }
    memset(l.grid, 0, ((size_t)l.gw * l.gw + 7) / 8);
    nc = 0;
    for (uint32_t i = 0; i < s->n_feats; i++) {
        const feat_t *f = &s->feats[-(int64_t)i - 1];
        for (int h = 0; h < f->n_hits; h++)
            if (st->rule[f->hits[h]].kind >= MAP_R_LABEL) cd[nc++] = (cand_t){ st->rule[f->hits[h]].priority, f->hits[h], i };
    }
    qsort(cd, nc, sizeof *cd, cmp_cand);
    int budget = 400;   /* line placements per canvas */
    for (uint32_t k = 0; k < nc; k++) {
        const feat_t *f = &s->feats[-(int64_t)cd[k].feat - 1];
        const map_rule_t *r = &st->rule[cd[k].rule];
        char str[200];
        label_text(f, r, str, sizeof str);
        bool has_text = r->color != 0xFF && str[0];
        text_t t;
        if (has_text && !shape(font, str, &t)) has_text = false;
        uint32_t h = has_text ? hash(str) : 0;
        if (has_text && !name_room(&l, h, false)) continue;
        bool ok;
        if (r->kind == MAP_R_LABEL) {
            if (!has_text || f->poi) continue;
            ok = place_line(&l, &s->a, f, r, &t, st, s->v->night, &budget);
        } else {
            if (isnan(f->lx)) continue;
            ok = place_point(&l, f, r, &t, st, s->v->night, has_text);
        }
        if (ok) { s->stats->labels++; if (has_text) name_room(&l, h, true); }
    }
    s->a = save;
}

/* ---- render ------------------------------------------------------------------------------------------ */

#define LAST_MAGIC 0x4D415056u   /* "MAPV": the work memory holds the features of the last complete render */
typedef struct { uint32_t magic, gen; rs_t s; } last_t;

static int cmp_u64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

int map_vec_render(const map_bind_t *b, const map_view_t *v, const map_font_t *font, map_still_current_fn cur,
                   void *cur_ctx, const map_work_t *work, map_canvas_t *out, map_stats_t *stats)
{
    map_stats_t dummy;
    if (!stats) stats = &dummy;
    memset(stats, 0, sizeof *stats);
    const map_file_t *f = b->f;
    const map_style_t *st = b->st;
    if (work->tile_len + 4096 > work->len || work->tile_len < sizeof(last_t)) return MAP_E_NOMEM;
    ((last_t *)work->mem)->magic = 0;   /* a render that stops half way leaves nothing for map_vec_labels */
    rs_t s;
    memset(&s, 0, sizeof s);
    s.b = b;
    s.v = v;
    s.stats = stats;
    s.w = out->w;
    s.h = out->h;
    s.a.lo = (uint8_t *)work->mem + work->tile_len;
    s.a.hi = (uint8_t *)(((uintptr_t)work->mem + work->len) & ~(uintptr_t)7);
    s.feats = (feat_t *)(void *)s.a.hi;
    uint16_t cb[MAP_STYLE_RULES];
    for (int i = 0, c = 0; i < st->n_rules; c += st->rule[i].n_cond, i++) cb[i] = (uint16_t)c;
    s.cond_base = cb;

    float zf = map_vec_zoom(v->lat, v->m_per_px);
    int zq = (int)floorf(zf + 0.5f);
    if (zq < 0) zq = 0;
    if (zq > 22) zq = 22;
    s.zq = zq;
    const map_sub_t *sub = map_file_sub(f, zq);
    stats->zoom = zf;
    stats->query_zoom = (uint8_t)zq;
    stats->base_zoom = sub->base;
    s.cx = out->w / 2.0;
    s.cy = out->h / 2.0;
    s.kx = DEG * EARTH_R * cos(v->lat * DEG) / v->m_per_px;
    s.ky = EARTH_R * cos(v->lat * DEG) / v->m_per_px;
    s.yc = merc_y(v->lat);

    /* tiles under the canvas */
    double lon0 = v->lon - s.cx / s.kx, lon1 = v->lon + s.cx / s.kx;
    double lat1 = atan(sinh(s.yc + s.cy / s.ky)) / DEG, lat0 = atan(sinh(s.yc - s.cy / s.ky)) / DEG;
    uint32_t tx0 = map_lon_to_tx(lon0, sub->base), tx1 = map_lon_to_tx(lon1, sub->base);
    uint32_t ty0 = map_lat_to_ty(lat1, sub->base), ty1 = map_lat_to_ty(lat0, sub->base);
    map_visit_t vis = { v->lang, on_poi, on_way, &s };
    uint16_t sea = (v->night ? st->night : st->day)[st->sea], bg = (v->night ? st->night : st->day)[st->bg];
    for (int y = 0; y < out->h; y++)
        for (int x = 0; x < out->w; x++) out->px[(size_t)y * out->stride + x] = bg;
    double t0 = now();
    for (uint32_t ty = ty0; ty <= ty1; ty++)
        for (uint32_t tx = tx0; tx <= tx1; tx++) {
            if (tx < sub->tx0 || tx > sub->tx1 || ty < sub->ty0 || ty > sub->ty1) continue;
            stats->tiles++;
            uint32_t before = s.n_feats;
            int e = map_tile_read(f, sub, tx, ty, zq, &vis, work->mem, work->tile_len);
            if (e == MAP_E_IO) return e;
            if (e) stats->tiles_bad++;
            if (cur && !cur(cur_ctx, v->gen)) return MAP_E_STALE;
            /* an all-sea tile with nothing in it: paint the sea (Mapsforge index flag) */
            uint64_t off, len;
            bool water;
            if (!e && s.n_feats == before && map_tile_index(f, sub, tx, ty, &off, &len, &water) == MAP_OK && water) {
                float ax = (float)(s.cx + (map_tx_to_lon(tx, sub->base) - v->lon) * s.kx);
                float bx = (float)(s.cx + (map_tx_to_lon(tx + 1, sub->base) - v->lon) * s.kx);
                float ay = (float)(s.cy - (merc_y(map_ty_to_lat(ty, sub->base)) - s.yc) * s.ky);
                float by = (float)(s.cy - (merc_y(map_ty_to_lat(ty + 1, sub->base)) - s.yc) * s.ky);
                for (int yy = (int)ceilf(ay - 0.5f); yy < (int)ceilf(by - 0.5f); yy++) hspan(out, yy, ax, bx, sea);
            }
        }
    if (s.dropped) stats->tiles_bad++;   /* features dropped for lack of memory */
    double t1 = now();
    stats->t_read_ms = t1 - t0;

    /* draw order: OSM layer, then rule order (as Mapsforge themes) */
    uint32_t ni = 0;
    for (uint32_t i = 0; i < s.n_feats; i++) {
        const feat_t *ft = &s.feats[-(int64_t)i - 1];
        for (int h = 0; h < ft->n_hits; h++) ni += st->rule[ft->hits[h]].kind <= MAP_R_LINE;
    }
    arena_t save = s.a;
    uint64_t *items = alloc(&s.a, (ni ? ni : 1) * sizeof *items);
    if (!items) { stats->mem_used = work->len; return MAP_E_NOMEM; }
    ni = 0;
    for (uint32_t i = 0; i < s.n_feats; i++) {
        const feat_t *ft = &s.feats[-(int64_t)i - 1];
        for (int h = 0; h < ft->n_hits; h++)
            if (st->rule[ft->hits[h]].kind <= MAP_R_LINE) items[ni++] = (uint64_t)ft->layer << 40 | (uint64_t)ft->hits[h] << 32 | i;
    }
    qsort(items, ni, sizeof *items, cmp_u64);
    const uint16_t *pal = v->night ? st->night : st->day;
    for (uint32_t k = 0; k < ni; k++) {
        const feat_t *ft = &s.feats[-(int64_t)(items[k] & 0xFFFFFFFF) - 1];
        const map_rule_t *r = &st->rule[(items[k] >> 32) & 0xFF];
        if (r->kind == MAP_R_AREA) draw_area(out, &s.a, ft, pal[r->color]);
        else draw_line(out, ft, r, width_at(r, zf), pal[r->color]);
    }
    s.a = save;
    double t2 = now();
    stats->t_draw_ms = t2 - t1;
    if (font && font->glyph) labels(&s, out, font, false, 0, 0);
    stats->t_label_ms = now() - t2;
    stats->mem_used = work->tile_len + (size_t)(s.a.lo - ((uint8_t *)work->mem + work->tile_len)) +
                      (size_t)((uint8_t *)s.feats - s.a.hi);
    /* the features stay in the work memory for map_vec_labels; the tile area keeps the bookkeeping */
    last_t *last = work->mem;
    last->magic = LAST_MAGIC;
    last->s = s;
    last->s.v = NULL;
    last->s.stats = NULL;
    last->s.cond_base = NULL;
    last->gen = v->gen;
    return MAP_OK;
}

int map_vec_labels(const map_work_t *work, const map_view_t *v, const map_font_t *font, map_canvas_t *screen, float ax,
                   float ay)
{
    last_t *last = work->mem;
    if (last->magic != LAST_MAGIC) return MAP_E_STALE;
    if (last->gen != v->gen) return MAP_E_STALE;
    rs_t s = last->s;
    map_stats_t st;
    memset(&st, 0, sizeof st);
    map_view_t vv = *v;
    s.v = &vv;
    s.stats = &st;
    labels(&s, screen, font, true, ax, ay);
    return MAP_OK;
}

/* ---- roads for fusion -------------------------------------------------------------------------------- */

static int roads_read(void *ctx, uint64_t off, void *buf, uint32_t len)
{
    map_roads_t *r = ctx;
    r->clock++;
    if (len <= sizeof r->idx[0].b) {
        for (int i = 0; i < 16; i++)
            if (r->idx[i].off == off + 1) { memcpy(buf, r->idx[i].b, len); return 0; }
        int e = r->src->read(r->src->rctx, off, buf, len);
        r->reads++;
        if (!e && len == sizeof r->idx[0].b) {
            int i = (int)(r->clock % 16);
            r->idx[i].off = off + 1;   /* +1: offset 0 never holds an index entry, 0 marks a free entry */
            memcpy(r->idx[i].b, buf, len);
        }
        return e;
    }
    int old = 0;
    for (int i = 0; i < MAP_ROADS_SLOTS; i++) {
        if (r->slot[i].len == len && r->slot[i].off == off) {
            memcpy(buf, r->mem + (size_t)i * r->slot_len, len);
            r->slot[i].age = r->clock;
            return 0;
        }
        if (r->slot[i].age < r->slot[old].age) old = i;
    }
    int e = r->src->read(r->src->rctx, off, buf, len);
    r->reads++;
    if (!e && len <= r->slot_len) {
        memcpy(r->mem + (size_t)old * r->slot_len, buf, len);
        r->slot[old].off = off;
        r->slot[old].len = len;
        r->slot[old].age = r->clock;
    }
    return e;
}

void map_roads_init(map_roads_t *r, const map_file_t *f, void *mem, size_t mem_len)
{
    memset(r, 0, sizeof *r);
    r->src = f;
    r->f = *f;
    r->f.read = roads_read;
    r->f.rctx = r;
    r->slot_len = mem_len / (MAP_ROADS_SLOTS + 2);
    r->mem = mem;
    r->decode = r->mem + r->slot_len * MAP_ROADS_SLOTS;
    r->decode_len = mem_len - r->slot_len * MAP_ROADS_SLOTS;
}

typedef struct { float d, qx, qy, ux, uy; uint32_t at, n; } rbest_t;   /* nearest point and unit direction, local m */

typedef struct {
    map_roads_t *r;
    geo_pt_t near;
    float radius;
    double kx, ky;             /* metres per degree */
    rbest_t best[MAP_ROADS_MAX];
    size_t max, nbest;
} rq_t;

static const char *const not_ridden[] = { "steps", "elevator", "platform", "proposed", "construction", "raceway",
                                          "bus_guideway", "corridor", "bus_stop", NULL };

static bool road_tag(const char *t)
{
    if (strncmp(t, "highway=", 8)) return false;
    for (int i = 0; not_ridden[i]; i++) if (!strcmp(t + 8, not_ridden[i])) return false;
    return true;
}

/* Node i in local metres round the query point. */
static float loc(const rq_t *q, const map_tile_t *t, const map_elem_t *e, uint32_t i, float *y)
{
    *y = (float)((t->tile_lat + e->pts[i * 2] * 1e-6 - q->near.lat) * q->ky);
    return (float)((t->tile_lon + e->pts[i * 2 + 1] * 1e-6 - q->near.lon) * q->kx);
}
static float dist(const rq_t *q, const map_tile_t *t, const map_elem_t *e, uint32_t i)
{
    float y, x = loc(q, t, e, i, &y);
    return hypotf(x, y);
}

static bool roads_way(void *ctx, const map_tile_t *t, const map_elem_t *e)
{
    rq_t *q = ctx;
    map_roads_t *r = q->r;
    bool road = false;
    for (int i = 0; i < e->n_tags && !road; i++) road = road_tag(r->f.way_tags[e->tag[i]]);
    if (!road) return true;
    uint32_t n = e->ring_len[0];
    float best = INFINITY, qx = 0, qy = 0, ux = 0, uy = 0;
    uint32_t bi = 0;
    float px = 0, py = 0;
    for (uint32_t i = 0; i < n; i++) {
        float y, x = loc(q, t, e, i, &y);
        if (i) {
            float dx = x - px, dy = y - py, l2 = dx * dx + dy * dy, u = l2 > 0 ? -(px * dx + py * dy) / l2 : 0;
            if (u < 0) u = 0;
            if (u > 1) u = 1;
            float d = hypotf(px + u * dx, py + u * dy);
            if (d < best && l2 > 0) {
                float l = sqrtf(l2);
                best = d; bi = i - 1; qx = px + u * dx; qy = py + u * dy; ux = dx / l; uy = dy / l;
            }
        }
        px = x; py = y;
    }
    if (!(best <= q->radius)) return true;
    /* the stretch within 3 x radius of the query, around the nearest segment */
    float lim = 3 * q->radius;
    uint32_t a = bi, b = bi + 1;
    while (a > 0 && dist(q, t, e, a - 1) <= lim) a--;
    while (b + 1 < n && dist(q, t, e, b + 1) <= lim) b++;
    uint32_t cnt = b - a + 1;
    /* A way that crosses tiles comes once per tile (Mapsforge stores it in each). Pieces that pass the query at the
     * same spot in the same direction are one road for fusion: keep the longer piece. */
    size_t slot = q->nbest;
    for (size_t i = 0; i < q->nbest; i++)
        if (fabsf(q->best[i].qx - qx) < 0.5f && fabsf(q->best[i].qy - qy) < 0.5f &&
            fabsf(q->best[i].ux * uy - q->best[i].uy * ux) < 0.09f) {   /* within ~5 deg, either way */
            if (q->best[i].n >= cnt) return true;
            slot = i;
        }
    if (slot == q->nbest && q->nbest == q->max) {   /* keep the max nearest: replace the farthest when full */
        slot = 0;
        for (size_t i = 1; i < q->nbest; i++) if (q->best[i].d > q->best[slot].d) slot = i;
        if (q->best[slot].d <= best) return true;
    }
    if (r->n_pts + cnt > MAP_ROADS_PTS) return true;   /* rare: a dense spot; nearer ways came first anyway */
    for (uint32_t i = 0; i < cnt; i++)
        r->pts[r->n_pts + i] = (geo_pt_t){ t->tile_lat + e->pts[(a + i) * 2] * 1e-6, t->tile_lon + e->pts[(a + i) * 2 + 1] * 1e-6 };
    q->best[slot] = (rbest_t){ best, qx, qy, ux, uy, (uint32_t)r->n_pts, cnt };
    r->n_pts += cnt;
    if (slot == q->nbest) q->nbest++;
    return true;
}

size_t map_roads_near(void *ctx, geo_pt_t near, float radius_m, route_t *out, size_t max)
{
    map_roads_t *r = ctx;
    if (!r || !r->src || !map_file_covers(r->src, near.lat, near.lon)) return 0;
    if (max > MAP_ROADS_MAX) max = MAP_ROADS_MAX;
    const map_sub_t *sub = &r->f.sub[0];
    for (int i = 1; i < r->f.n_sub; i++) if (r->f.sub[i].zmax > sub->zmax) sub = &r->f.sub[i];
    rq_t q;
    memset(&q, 0, sizeof q);
    q.r = r;
    q.near = near;
    q.radius = radius_m;
    q.max = max;
    q.ky = DEG * EARTH_R;
    q.kx = q.ky * cos(near.lat * DEG);
    r->n_pts = 0;
    double dlat = radius_m / q.ky, dlon = radius_m / q.kx;
    uint32_t tx0 = map_lon_to_tx(near.lon - dlon, sub->base), tx1 = map_lon_to_tx(near.lon + dlon, sub->base);
    uint32_t ty0 = map_lat_to_ty(near.lat + dlat, sub->base), ty1 = map_lat_to_ty(near.lat - dlat, sub->base);
    map_visit_t vis = { NULL, NULL, roads_way, &q };
    for (uint32_t ty = ty0; ty <= ty1; ty++)
        for (uint32_t tx = tx0; tx <= tx1; tx++)
            map_tile_read(&r->f, sub, tx, ty, sub->zmax, &vis, r->decode, r->decode_len);
    /* nearest first */
    for (size_t i = 1; i < q.nbest; i++)
        for (size_t j = i; j > 0 && q.best[j].d < q.best[j - 1].d; j--) {
            rbest_t tmp = q.best[j]; q.best[j] = q.best[j - 1]; q.best[j - 1] = tmp;
        }
    for (size_t i = 0; i < q.nbest; i++) out[i] = (route_t){ &r->pts[q.best[i].at], q.best[i].n };
    return q.nbest;
}
