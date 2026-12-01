#include "map_file.h"
#include <math.h>
#include <string.h>

#ifndef M_PI                       /* not in strict ISO C */
#define M_PI 3.14159265358979323846
#endif

#define MAGIC "mapsforge binary OSM"
#define NAME_MAX_B 256             /* longest name, house number or ref kept; longer ones are cut on a UTF-8 boundary */

/* Bounds-checked cursor over a buffer: any overrun sets bad and returns zeros from then on. */
typedef struct { const uint8_t *p, *end; bool bad; } rd_t;

static bool need(rd_t *r, size_t n)
{
    if (r->bad || (size_t)(r->end - r->p) < n) { r->bad = true; return false; }
    return true;
}
static uint32_t u8(rd_t *r) { return need(r, 1) ? *r->p++ : 0; }
static uint32_t u16(rd_t *r) { if (!need(r, 2)) return 0; uint32_t v = (uint32_t)r->p[0] << 8 | r->p[1]; r->p += 2; return v; }
static uint32_t u32(rd_t *r)
{
    if (!need(r, 4)) return 0;
    uint32_t v = (uint32_t)r->p[0] << 24 | (uint32_t)r->p[1] << 16 | (uint32_t)r->p[2] << 8 | r->p[3];
    r->p += 4;
    return v;
}
static uint64_t u64(rd_t *r) { uint64_t hi = u32(r); return hi << 32 | u32(r); }
static void skip(rd_t *r, size_t n) { if (need(r, n)) r->p += n; }

static uint32_t vbe_u(rd_t *r)
{
    uint32_t v = 0;
    for (int shift = 0; shift < 35; shift += 7) {
        uint32_t b = u8(r);
        v |= (b & 0x7f) << shift;
        if (!(b & 0x80)) return v;
    }
    r->bad = true;
    return 0;
}

static int32_t vbe_s(rd_t *r)
{
    uint32_t v = 0;
    for (int shift = 0; shift < 35; shift += 7) {
        uint32_t b = u8(r);
        if (b & 0x80) { v |= (b & 0x7f) << shift; continue; }
        v |= (b & 0x3f) << shift;
        return (int32_t)((b & 0x40) ? 0u - v : v);   /* unsigned negation: a corrupt 2^31 must not overflow */
    }
    r->bad = true;
    return 0;
}

/* A string field: returns its bytes in the buffer (not terminated). */
static const uint8_t *str(rd_t *r, uint32_t *len)
{
    *len = vbe_u(r);
    if (!need(r, *len)) { *len = 0; return NULL; }
    const uint8_t *s = r->p;
    r->p += *len;
    return s;
}

static void copy_str(char *dst, size_t cap, const uint8_t *s, uint32_t n)
{
    if (n >= cap) {
        n = (uint32_t)cap - 1;
        while (n && (s[n] & 0xC0) == 0x80) n--;   /* do not split a UTF-8 sequence */
    }
    memcpy(dst, s, n);
    dst[n] = 0;
}

/* --- header ------------------------------------------------------------------------------------------- */

int64_t map_file_header_mem(map_read_fn read, void *rctx)
{
    uint8_t b[24];
    if (read(rctx, 0, b, sizeof b) < 0) return MAP_E_IO;
    if (memcmp(b, MAGIC, 20)) return MAP_E_MAGIC;
    return ((int64_t)b[20] << 24 | (int64_t)b[21] << 16 | (int64_t)b[22] << 8 | b[23]);
}

static int read_tags(rd_t *r, uint16_t *n, const char ***out, char **pool, char *pool_end)
{
    *n = (uint16_t)u16(r);
    *pool = (char *)(((uintptr_t)*pool + 7) & ~(uintptr_t)7);     /* the previous table ends in strings */
    if (*pool > pool_end) return MAP_E_NOMEM;
    const char **tab = (const char **)(void *)*pool;
    size_t tab_b = ((size_t)*n * sizeof *tab + 7) & ~(size_t)7;
    if ((size_t)(pool_end - *pool) < tab_b) return MAP_E_NOMEM;
    *pool += tab_b;
    for (uint16_t i = 0; i < *n; i++) {
        uint32_t len;
        const uint8_t *s = str(r, &len);
        if (r->bad) return MAP_E_CORRUPT;
        if ((size_t)(pool_end - *pool) < len + 1) return MAP_E_NOMEM;
        memcpy(*pool, s, len);
        (*pool)[len] = 0;
        tab[i] = *pool;
        *pool += len + 1;
    }
    *out = tab;
    return MAP_OK;
}

int map_file_open(map_file_t *f, map_read_fn read, void *rctx, uint64_t file_size, void *mem, size_t mem_len)
{
    memset(f, 0, sizeof *f);
    f->read = read;
    f->rctx = rctx;
    int64_t hs = map_file_header_mem(read, rctx);
    if (hs < 0) return (int)hs;
    if (hs < 50 || (uint64_t)hs > (file_size ? file_size : UINT32_MAX)) return MAP_E_CORRUPT;
    /* The header goes to the end of mem, the tag table and strings fill mem from the start; the pool can
     * catch up with the header bytes only after they have been read. */
    if (mem_len < (size_t)hs * 2 + 64) return MAP_E_NOMEM;
    uint8_t *hb = (uint8_t *)mem + mem_len - (size_t)hs;
    if (read(rctx, 24, hb, (uint32_t)hs) < 0) return MAP_E_IO;
    rd_t r = { hb, hb + hs, false };
    f->version = u32(&r);
    if (f->version < MAP_VERSION_MIN || f->version > MAP_VERSION_MAX) return MAP_E_VERSION;
    f->file_size = u64(&r);
    if (file_size && f->file_size != file_size) return MAP_E_CORRUPT;
    f->created_ms = (int64_t)u64(&r);
    f->min_lat = (int32_t)u32(&r);
    f->min_lon = (int32_t)u32(&r);
    f->max_lat = (int32_t)u32(&r);
    f->max_lon = (int32_t)u32(&r);
    f->tile_px = (uint16_t)u16(&r);
    uint32_t len;
    str(&r, &len);                                  /* projection: "Mercator" is the only one defined */
    uint32_t flags = u8(&r);
    f->debug = flags & 0x80;
    if (flags & 0x40) { f->has_start = true; f->start_lat = (int32_t)u32(&r); f->start_lon = (int32_t)u32(&r); }
    if (flags & 0x20) u8(&r);                       /* start zoom */
    if (flags & 0x10) { const uint8_t *s = str(&r, &len); if (s) copy_str(f->lang, sizeof f->lang, s, len); }
    if (flags & 0x08) str(&r, &len);                /* comment */
    if (flags & 0x04) str(&r, &len);                /* created by */
    if (r.bad) return MAP_E_CORRUPT;
    char *pool = mem, *pool_end = (char *)hb;
    int e = read_tags(&r, &f->n_poi_tags, &f->poi_tags, &pool, pool_end);
    if (e) return e;
    e = read_tags(&r, &f->n_way_tags, &f->way_tags, &pool, pool_end);
    if (e) return e;
    uint32_t n = u8(&r);
    if (n == 0 || n > MAP_SUB_MAX) return MAP_E_CORRUPT;
    f->n_sub = (uint8_t)n;
    uint64_t total = f->file_size ? f->file_size : UINT64_MAX;
    for (uint32_t i = 0; i < n; i++) {
        map_sub_t *s = &f->sub[i];
        s->base = (uint8_t)u8(&r);
        s->zmin = (uint8_t)u8(&r);
        s->zmax = (uint8_t)u8(&r);
        s->start = u64(&r);
        s->size = u64(&r);
        if (r.bad || s->zmin > s->base || s->base > s->zmax || s->zmax > 30 || s->start < (uint64_t)hs + 24 ||
            s->size > total || s->start > total - s->size)
            return MAP_E_CORRUPT;
        s->tx0 = map_lon_to_tx(f->min_lon / 1e6, s->base);
        s->tx1 = map_lon_to_tx(f->max_lon / 1e6, s->base);
        s->ty0 = map_lat_to_ty(f->max_lat / 1e6, s->base);
        s->ty1 = map_lat_to_ty(f->min_lat / 1e6, s->base);
        uint64_t tiles = (uint64_t)(s->tx1 - s->tx0 + 1) * (s->ty1 - s->ty0 + 1);
        if (tiles * 5 + (f->debug ? 16 : 0) > s->size) return MAP_E_CORRUPT;
    }
    return r.bad ? MAP_E_CORRUPT : MAP_OK;
}

bool map_file_covers(const map_file_t *f, double lat, double lon)
{
    return lat * 1e6 >= f->min_lat && lat * 1e6 <= f->max_lat && lon * 1e6 >= f->min_lon && lon * 1e6 <= f->max_lon;
}

const map_sub_t *map_file_sub(const map_file_t *f, int z)
{
    const map_sub_t *lo = NULL, *hi = NULL;
    for (int i = 0; i < f->n_sub; i++) {
        const map_sub_t *s = &f->sub[i];
        if (z >= s->zmin && z <= s->zmax) return s;
        if (!lo || s->zmin < lo->zmin) lo = s;
        if (!hi || s->zmax > hi->zmax) hi = s;
    }
    return lo && z < lo->zmin ? lo : hi;
}

/* --- projection --------------------------------------------------------------------------------------- */

static uint32_t clamp_tile(double t, int z)
{
    double n = ldexp(1.0, z);
    if (t < 0) return 0;
    if (t >= n) return (uint32_t)(n - 1);
    return (uint32_t)t;
}
uint32_t map_lon_to_tx(double lon, int z) { return clamp_tile(floor((lon + 180.0) / 360.0 * ldexp(1.0, z)), z); }
uint32_t map_lat_to_ty(double lat, int z)
{
    if (lat > 85.05112878) lat = 85.05112878;
    if (lat < -85.05112878) lat = -85.05112878;
    double s = sin(lat * M_PI / 180.0);
    return clamp_tile(floor((0.5 - log((1 + s) / (1 - s)) / (4 * M_PI)) * ldexp(1.0, z)), z);
}
double map_tx_to_lon(double tx, int z) { return tx / ldexp(1.0, z) * 360.0 - 180.0; }
double map_ty_to_lat(double ty, int z) { return 180.0 / M_PI * atan(sinh(M_PI * (1 - 2 * ty / ldexp(1.0, z)))); }

/* --- tiles -------------------------------------------------------------------------------------------- */

/* Picks the name in lang from a v4+ multilingual name "default\rlang\bname\r...": exact language, else the
 * default. */
static void localise(char *dst, size_t cap, const uint8_t *s, uint32_t n, const char *lang)
{
    const uint8_t *end = s + n, *def_end = memchr(s, '\r', n);
    if (!def_end) def_end = end;
    if (lang && *lang) {
        size_t ll = strlen(lang);
        for (const uint8_t *p = def_end; p < end;) {
            p++;                                            /* past \r */
            const uint8_t *e = memchr(p, '\r', (size_t)(end - p));
            if (!e) e = end;
            const uint8_t *bs = memchr(p, '\b', (size_t)(e - p));
            if (bs && (size_t)(bs - p) == ll && !memcmp(p, lang, ll)) { copy_str(dst, cap, bs + 1, (uint32_t)(e - bs - 1)); return; }
            p = e;
        }
    }
    copy_str(dst, cap, s, (uint32_t)(def_end - s));
}

/* Tag ids, then the values of wildcard tags (v5: "key=%b" byte, %h short, %i int, %f float, %s string),
 * which are skipped: rendering matches on the key. */
static void read_tag_ids(rd_t *r, map_elem_t *e, uint32_t n, const char **tab, uint16_t ntab)
{
    e->n_tags = (uint8_t)n;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t id = vbe_u(r);
        if (id >= ntab) { r->bad = true; return; }
        e->tag[i] = (uint16_t)id;
    }
    for (uint32_t i = 0; i < n; i++) {
        const char *eq = strchr(tab[e->tag[i]], '=');
        if (!eq || eq[1] != '%' || !eq[2] || eq[3]) continue;
        switch (eq[2]) {
        case 'b': skip(r, 1); break;
        case 'h': skip(r, 2); break;
        case 'i': case 'f': skip(r, 4); break;
        case 's': { uint32_t l; str(r, &l); break; }
        default: break;
        }
    }
}

typedef struct { char name[NAME_MAX_B], house[NAME_MAX_B], ref[NAME_MAX_B]; } names_t;

/* Coordinates of one way data block into the free region [lo, hi): points grow up, ring lengths grow down. */
static int read_block(rd_t *r, bool dbl, map_elem_t *e, uint8_t *lo, uint8_t *hi)
{
    uint32_t nr = vbe_u(r);
    if (r->bad || nr == 0 || nr > (uint32_t)(r->end - r->p)) return MAP_E_CORRUPT;
    uint32_t *rl = (uint32_t *)(void *)(hi - (size_t)nr * 4);
    lo = (uint8_t *)(((uintptr_t)lo + 3) & ~(uintptr_t)3);
    if ((uint8_t *)rl < lo) return MAP_E_NOMEM;
    int32_t *pt = (int32_t *)(void *)lo;
    size_t cap = (size_t)((uint8_t *)rl - lo) / 8, used = 0;
    for (uint32_t k = 0; k < nr; k++) {
        uint32_t nn = vbe_u(r);
        if (r->bad || nn < 2 || nn > (uint32_t)(r->end - r->p)) return MAP_E_CORRUPT;
        if (used + nn > cap) return MAP_E_NOMEM;
        /* unsigned sums: corrupt deltas wrap instead of overflowing */
        uint32_t la = (uint32_t)vbe_s(r), lo_ = (uint32_t)vbe_s(r), dla = 0, dlo = 0;
        pt[used * 2] = (int32_t)la; pt[used * 2 + 1] = (int32_t)lo_;
        for (uint32_t j = 1; j < nn; j++) {
            uint32_t a = (uint32_t)vbe_s(r), b = (uint32_t)vbe_s(r);
            if (dbl) { dla += a; dlo += b; } else { dla = a; dlo = b; }
            la += dla; lo_ += dlo;
            pt[(used + j) * 2] = (int32_t)la; pt[(used + j) * 2 + 1] = (int32_t)lo_;
        }
        rl[k] = nn;
        used += nn;
    }
    if (r->bad) return MAP_E_CORRUPT;
    e->n_rings = nr;
    e->ring_len = rl;
    e->pts = pt;
    return MAP_OK;
}

int map_tile_index(const map_file_t *f, const map_sub_t *s, uint32_t tx, uint32_t ty, uint64_t *off, uint64_t *len,
                   bool *water)
{
    *off = *len = 0;
    *water = false;
    if (tx < s->tx0 || tx > s->tx1 || ty < s->ty0 || ty > s->ty1) return MAP_OK;
    uint32_t cols = s->tx1 - s->tx0 + 1;
    uint64_t idx = (uint64_t)(ty - s->ty0) * cols + (tx - s->tx0);
    uint64_t ntiles = (uint64_t)cols * (s->ty1 - s->ty0 + 1);
    uint8_t ib[10];
    uint32_t ilen = idx + 1 < ntiles ? 10 : 5;   /* this entry and the next: the tile ends where the next starts */
    if (f->read(f->rctx, s->start + (f->debug ? 16 : 0) + idx * 5, ib, ilen) < 0) return MAP_E_IO;
    uint64_t e0 = (uint64_t)ib[0] << 32 | (uint64_t)ib[1] << 24 | (uint64_t)ib[2] << 16 | (uint64_t)ib[3] << 8 | ib[4];
    uint64_t start = e0 & 0x7FFFFFFFFFull, next = s->size;
    if (ilen == 10)
        next = ((uint64_t)ib[5] << 32 | (uint64_t)ib[6] << 24 | (uint64_t)ib[7] << 16 | (uint64_t)ib[8] << 8 | ib[9]) & 0x7FFFFFFFFFull;
    if (start > s->size || next > s->size || next < start) return MAP_E_CORRUPT;
    *off = start;
    *len = next - start;
    *water = (e0 >> 39) & 1;
    return MAP_OK;
}

int map_tile_read(const map_file_t *f, const map_sub_t *s, uint32_t tx, uint32_t ty, int z, const map_visit_t *v,
                  void *mem, size_t mem_len)
{
    if (z < s->zmin) z = s->zmin;
    if (z > s->zmax) z = s->zmax;
    uint64_t off, blen;
    bool water;
    int err = map_tile_index(f, s, tx, ty, &off, &blen, &water);
    if (err || blen == 0) return err;
    map_tile_t t = { map_ty_to_lat(ty, s->base), map_tx_to_lon(tx, s->base), tx, ty, s->base };
    size_t fixed = sizeof(names_t) + 8;
    if (blen + fixed + 64 > mem_len) return MAP_E_NOMEM;
    uint8_t *buf = mem;
    if (f->read(f->rctx, s->start + off, buf, (uint32_t)blen) < 0) return MAP_E_IO;
    names_t *nm = (names_t *)(void *)(((uintptr_t)buf + (uintptr_t)blen + 7) & ~(uintptr_t)7);
    uint8_t *free_lo = (uint8_t *)(nm + 1), *free_hi = (uint8_t *)mem + mem_len;
    free_hi = (uint8_t *)((uintptr_t)free_hi & ~(uintptr_t)3);

    rd_t r = { buf, buf + blen, false };
    if (f->debug) skip(&r, 32);
    uint32_t pois = 0, ways = 0;
    for (int zz = s->zmin; zz <= s->zmax; zz++) {
        uint32_t p = vbe_u(&r), w = vbe_u(&r);
        if (zz <= z) { pois += p; ways += w; }
    }
    uint32_t first_way = vbe_u(&r);
    if (r.bad || first_way > (uint32_t)(r.end - r.p)) return MAP_E_CORRUPT;
    const uint8_t *way_start = r.p + first_way;

    for (uint32_t i = 0; v->poi && i < pois; i++) {
        map_elem_t e;
        memset(&e, 0, sizeof e);
        if (f->debug) skip(&r, 32);
        int32_t p[2];
        p[0] = vbe_s(&r);
        p[1] = vbe_s(&r);
        uint32_t sp = u8(&r);
        e.layer = (uint8_t)(sp >> 4);
        read_tag_ids(&r, &e, sp & 15, f->poi_tags, f->n_poi_tags);
        uint32_t fl = u8(&r), len;
        const uint8_t *sv;
        if (fl & 0x80) { sv = str(&r, &len); if (sv) { localise(nm->name, sizeof nm->name, sv, len, v->lang); e.name = nm->name; } }
        if (fl & 0x40) { sv = str(&r, &len); if (sv) { copy_str(nm->house, sizeof nm->house, sv, len); e.house = nm->house; } }
        if (fl & 0x20) { e.has_elev = true; e.elevation = vbe_s(&r); }
        if (r.bad) return MAP_E_CORRUPT;
        static const uint32_t one = 1;
        e.n_rings = 1;
        e.ring_len = &one;
        e.pts = p;
        if (!v->poi(v->ctx, &t, &e)) return MAP_OK;
    }
    if (!v->way) return MAP_OK;
    r.p = way_start;
    for (uint32_t i = 0; i < ways; i++) {
        map_elem_t e;
        memset(&e, 0, sizeof e);
        if (f->debug) skip(&r, 32);
        uint32_t size = vbe_u(&r);
        if (r.bad || size > (uint32_t)(r.end - r.p)) return MAP_E_CORRUPT;
        rd_t w = { r.p, r.p + size, false };
        r.p += size;
        e.subtiles = (uint16_t)u16(&w);
        uint32_t sp = u8(&w);
        e.layer = (uint8_t)(sp >> 4);
        read_tag_ids(&w, &e, sp & 15, f->way_tags, f->n_way_tags);
        uint32_t fl = u8(&w), len;
        const uint8_t *sv;
        if (fl & 0x80) { sv = str(&w, &len); if (sv) { localise(nm->name, sizeof nm->name, sv, len, v->lang); e.name = nm->name; } }
        if (fl & 0x40) { sv = str(&w, &len); if (sv) { copy_str(nm->house, sizeof nm->house, sv, len); e.house = nm->house; } }
        if (fl & 0x20) { sv = str(&w, &len); if (sv) { copy_str(nm->ref, sizeof nm->ref, sv, len); e.ref = nm->ref; } }
        if (fl & 0x10) { e.has_label = true; e.label_dlat = vbe_s(&w); e.label_dlon = vbe_s(&w); }
        uint32_t blocks = (fl & 0x08) ? vbe_u(&w) : 1;
        if (w.bad || blocks == 0 || blocks > size) return MAP_E_CORRUPT;
        for (uint32_t b = 0; b < blocks; b++) {
            int err = read_block(&w, fl & 0x04, &e, free_lo, free_hi);
            if (err) return err;
            if (!v->way(v->ctx, &t, &e)) return MAP_OK;
        }
    }
    return MAP_OK;
}
