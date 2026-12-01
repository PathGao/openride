/* Mapsforge .map decoding, style parsing, rendering and road lookup (MAPFORMAT §2 to §8).
 * A small file is written here byte by byte from the public specification; the real-data test reads a public
 * .map (MAP_TEST_FILE, fetched by firmware/tools/fetch_testmap.sh) and is skipped when it is not there. */
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "fusion.h"
#include "map_vec.h"

_Static_assert(MAP_ROADS_MAX == FUSION_ROADS_MAX, "map_roads_near fills what fusion asks for");

/* ---- a tiny writer for the test file ---- */

typedef struct { uint8_t *b; size_t n, cap; } buf_t;
static void put(buf_t *o, const void *p, size_t n)
{
    if (o->n + n > o->cap) { o->cap = (o->n + n) * 2 + 256; o->b = realloc(o->b, o->cap); }
    memcpy(o->b + o->n, p, n);
    o->n += n;
}
static void be(buf_t *o, uint64_t v, int n) { for (int i = n - 1; i >= 0; i--) { uint8_t c = (uint8_t)(v >> (8 * i)); put(o, &c, 1); } }
static void vu(buf_t *o, uint32_t v)
{
    while (v >= 0x80) { uint8_t c = (uint8_t)(v & 0x7f) | 0x80; put(o, &c, 1); v >>= 7; }
    uint8_t c = (uint8_t)v;
    put(o, &c, 1);
}
static void vs(buf_t *o, int32_t v)
{
    uint32_t m = v < 0 ? (uint32_t)-v : (uint32_t)v;
    while (m >= 0x40) { uint8_t c = (uint8_t)(m & 0x7f) | 0x80; put(o, &c, 1); m >>= 7; }
    uint8_t c = (uint8_t)m | (v < 0 ? 0x40 : 0);
    put(o, &c, 1);
}
static void str(buf_t *o, const char *s) { vu(o, (uint32_t)strlen(s)); put(o, s, strlen(s)); }
static void sig(buf_t *o, const char *s) { char b[32]; memset(b, ' ', 32); memcpy(b, s, strlen(s)); put(o, b, 32); }

enum { T_CAFE, T_CITY };                                   /* POI tags */
enum { W_PRIMARY, W_WATER, W_HEIGHT, W_STEPS };            /* way tags */
static const char *poi_tags[] = { "amenity=cafe", "place=city" };
static const char *way_tags[] = { "highway=primary", "natural=water", "height=%f", "highway=steps" };

static uint32_t TX, TY;                                    /* the data tile at z14 */
static int EXTRA;                                          /* way 6: 1 a short piece of way 1, as a way crossing tiles comes;
                                                              2 coordinates that overflow 32 bits */
static double TLAT, TLON;                                  /* its top-left corner */

/* One way record: debug signature, size, then the body. */
static void way(buf_t *t, bool dbg, const buf_t *body)
{
    if (dbg) sig(t, "---WayStart1---");
    vu(t, (uint32_t)body->n);
    put(t, body->b, body->n);
}

static void way_head(buf_t *w, int ntags, const int *tags, uint8_t flags)
{
    be(w, 0xFFFF, 2);                                       /* sub-tile bitmap */
    uint8_t sp = (uint8_t)(5 << 4 | ntags);
    put(w, &sp, 1);
    for (int i = 0; i < ntags; i++) vu(w, (uint32_t)tags[i]);
    if (flags != 0xFF) put(w, &flags, 1);
}

static buf_t make_tile(bool dbg)
{
    buf_t t = { 0 }, pois = { 0 };
    if (dbg) sig(&t, "###TileStart###");
    vu(&t, 1); vu(&t, 1);                                   /* z12: 1 POI, 1 way */
    vu(&t, 0); vu(&t, 1);                                   /* z13: +1 way */
    vu(&t, 0); vu(&t, EXTRA ? 4 : 3);                       /* z14: +3 ways (+1) */
    /* POI: place=city with a multilingual name and an elevation */
    if (dbg) sig(&pois, "***POIStart7***");
    vs(&pois, -12000); vs(&pois, 6000);
    uint8_t sp = 5 << 4 | 2;
    put(&pois, &sp, 1);
    vu(&pois, T_CITY); vu(&pois, T_CAFE);
    uint8_t fl = 0x80 | 0x20;
    put(&pois, &fl, 1);
    str(&pois, "西湖\ren\bWest Lake\rzh-Hant\b西湖H");
    vs(&pois, -3);
    vu(&t, (uint32_t)pois.n);                               /* first way offset */
    put(&t, pois.b, pois.n);

    buf_t w = { 0 };
    /* 1: primary across the tile, single delta, named */
    int tp[] = { W_PRIMARY };
    way_head(&w, 1, tp, 0x80);
    str(&w, "延安路");
    vu(&w, 1); vu(&w, 3);
    vs(&w, -9000); vs(&w, 0); vs(&w, 0); vs(&w, 11000); vs(&w, 0); vs(&w, 11000);
    way(&t, dbg, &w); w.n = 0;
    /* 2: water with a hole: one block, two rings */
    int tw[] = { W_WATER };
    way_head(&w, 1, tw, 0);
    vu(&w, 2);
    vu(&w, 5);
    vs(&w, -2000); vs(&w, 2000); vs(&w, 0); vs(&w, 6000); vs(&w, -6000); vs(&w, 0); vs(&w, 0); vs(&w, -6000); vs(&w, 6000); vs(&w, 0);
    vu(&w, 5);
    vs(&w, -4000); vs(&w, 4000); vs(&w, 0); vs(&w, 2000); vs(&w, -2000); vs(&w, 0); vs(&w, 0); vs(&w, -2000); vs(&w, 2000); vs(&w, 0);
    way(&t, dbg, &w); w.n = 0;
    /* 3: primary going south, double delta, name, ref and label position */
    way_head(&w, 1, tp, 0x80 | 0x20 | 0x10 | 0x04);
    str(&w, "中山路"); str(&w, "G104");
    vs(&w, -6000); vs(&w, 0);
    vu(&w, 1); vu(&w, 4);
    vs(&w, -1000); vs(&w, 15000); vs(&w, -4000); vs(&w, 0); vs(&w, 0); vs(&w, 0); vs(&w, 0); vs(&w, 0);
    way(&t, dbg, &w); w.n = 0;
    /* 4: steps with a wildcard value (height=%f, 4 bytes) before the flags */
    int ts[] = { W_STEPS, W_HEIGHT };
    way_head(&w, 2, ts, 0xFF);
    be(&w, 0x41480000, 4);                                  /* 12.5f */
    fl = 0;
    put(&w, &fl, 1);
    vu(&w, 1); vu(&w, 2);
    vs(&w, -15000); vs(&w, 1000); vs(&w, 0); vs(&w, 2000);
    way(&t, dbg, &w); w.n = 0;
    /* 5: primary stored as two data blocks */
    way_head(&w, 1, tp, 0x08);
    vu(&w, 2);
    vu(&w, 1); vu(&w, 2); vs(&w, -17000); vs(&w, 1000); vs(&w, 0); vs(&w, 4000);
    vu(&w, 1); vu(&w, 2); vs(&w, -17000); vs(&w, 10000); vs(&w, 0); vs(&w, 4000);
    way(&t, dbg, &w); w.n = 0;
    if (EXTRA == 1) {   /* 3 nodes on way 1 round lon +0.005 */
        way_head(&w, 1, tp, 0);
        vu(&w, 1); vu(&w, 3);
        vs(&w, -9000); vs(&w, 4700); vs(&w, 0); vs(&w, 300); vs(&w, 0); vs(&w, 300);
        way(&t, dbg, &w);
    } else if (EXTRA == 2) {   /* double delta from a node on way 1: lat and lon run past 2^31; then deltas of -2^31 */
        static const uint8_t min_s[] = { 0x80, 0x80, 0x80, 0x80, 0x48 };
        way_head(&w, 1, tp, 0x04);
        vu(&w, 1); vu(&w, 4);
        vs(&w, -9000); vs(&w, 4000); vs(&w, 2000000000); vs(&w, 2000000000); vs(&w, 0); vs(&w, 0);
        put(&w, min_s, 5); put(&w, min_s, 5);
        way(&t, dbg, &w);
    }
    free(w.b);
    free(pois.b);
    return t;
}

/* Header + one sub-file (base 14, zooms 12..14) of two tiles in a row; the second is empty. */
static buf_t make_file(bool dbg, uint32_t version)
{
    double lat = 30.25, lon = 120.15;
    TX = map_lon_to_tx(lon, 14);
    TY = map_lat_to_ty(lat, 14);
    TLAT = map_ty_to_lat(TY, 14);
    TLON = map_tx_to_lon(TX, 14);
    double lat1 = map_ty_to_lat(TY + 1, 14), lon2 = map_tx_to_lon(TX + 2, 14);
    buf_t h = { 0 };
    be(&h, version, 4);
    size_t size_at = h.n;
    be(&h, 0, 8);                                           /* file size, patched below */
    be(&h, 1700000000000ull, 8);
    be(&h, (uint32_t)(int32_t)((lat1 + 1e-4) * 1e6), 4);
    be(&h, (uint32_t)(int32_t)((TLON + 1e-4) * 1e6), 4);
    be(&h, (uint32_t)(int32_t)((TLAT - 1e-4) * 1e6), 4);
    be(&h, (uint32_t)(int32_t)((lon2 - 1e-4) * 1e6), 4);
    be(&h, 256, 2);
    str(&h, "Mercator");
    uint8_t fl = (dbg ? 0x80 : 0) | 0x10 | 0x08;
    put(&h, &fl, 1);
    str(&h, "zh,en");
    str(&h, "test");
    be(&h, 2, 2);
    for (int i = 0; i < 2; i++) str(&h, poi_tags[i]);
    be(&h, 4, 2);
    for (int i = 0; i < 4; i++) str(&h, way_tags[i]);
    uint8_t one = 1, z[3] = { 14, 12, 14 };
    put(&h, &one, 1);
    put(&h, z, 3);
    size_t start_at = h.n;
    be(&h, 0, 8);
    be(&h, 0, 8);
    buf_t tile = make_tile(dbg);
    size_t head = 20 + 4 + h.n;
    size_t idx = (dbg ? 16 : 0) + 10;
    uint64_t sub_size = idx + tile.n;
    buf_t f = { 0 };
    put(&f, "mapsforge binary OSM", 20);
    be(&f, h.n, 4);
    for (int i = 0; i < 8; i++) h.b[size_at + i] = (uint8_t)((head + sub_size) >> (8 * (7 - i)));
    for (int i = 0; i < 8; i++) h.b[start_at + i] = (uint8_t)(head >> (8 * (7 - i)));
    for (int i = 0; i < 8; i++) h.b[start_at + 8 + i] = (uint8_t)(sub_size >> (8 * (7 - i)));
    put(&f, h.b, h.n);
    if (dbg) put(&f, "+++IndexStart+++", 16);
    be(&f, idx, 5);
    be(&f, sub_size | (1ull << 39), 5);                     /* empty, water flag set */
    put(&f, tile.b, tile.n);
    free(h.b);
    free(tile.b);
    return f;
}

typedef struct { const uint8_t *b; size_t n; int reads; bool fail; } mem_file_t;
static int mem_read(void *ctx, uint64_t off, void *buf, uint32_t len)
{
    mem_file_t *m = ctx;
    m->reads++;
    if (m->fail || off > m->n || len > m->n - off) return -1;
    memcpy(buf, m->b + off, len);
    return 0;
}

static uint8_t hdr_mem[1 << 16], work_mem[8 << 20];

/* ---- decoding ---- */

typedef struct {
    int pois, ways;
    char poi_name[64], way_name[6][32], way_ref[6][16];
    int32_t poi_elev;
    int32_t pts[6][16];
    uint32_t npts[6], rings[6];
    bool label[6];
    int32_t lab[2];
    uint8_t ntags[6];
} seen_t;

static bool v_poi(void *ctx, const map_tile_t *t, const map_elem_t *e)
{
    seen_t *s = ctx;
    s->pois++;
    if (e->name) strcpy(s->poi_name, e->name);
    s->poi_elev = e->has_elev ? e->elevation : 9999;
    return true;
}

static bool v_way(void *ctx, const map_tile_t *t, const map_elem_t *e)
{
    seen_t *s = ctx;
    int i = s->ways++;
    if (i >= 6) return true;
    if (e->name) strcpy(s->way_name[i], e->name);
    if (e->ref) strcpy(s->way_ref[i], e->ref);
    uint32_t n = 0;
    for (uint32_t r = 0; r < e->n_rings; r++) n += e->ring_len[r];
    s->npts[i] = n;
    s->rings[i] = e->n_rings;
    for (uint32_t k = 0; k < n * 2 && k < 16; k++) s->pts[i][k] = e->pts[k];
    s->label[i] = e->has_label;
    if (e->has_label) { s->lab[0] = e->label_dlat; s->lab[1] = e->label_dlon; }
    s->ntags[i] = e->n_tags;
    return true;
}

static void header(void)
{
    buf_t b = make_file(false, 5);
    mem_file_t m = { b.b, b.n };
    map_file_t f;
    CHECK_EQ(map_file_open(&f, mem_read, &m, b.n, hdr_mem, sizeof hdr_mem), MAP_OK);
    CHECK_EQ(f.version, 5);
    CHECK_EQ(f.n_sub, 1);
    CHECK_EQ(f.sub[0].base, 14);
    CHECK_EQ(f.sub[0].tx1 - f.sub[0].tx0, 1);
    CHECK_EQ(f.sub[0].ty1 - f.sub[0].ty0, 0);
    CHECK(!strcmp(f.lang, "zh,en"));
    CHECK_EQ(f.n_way_tags, 4);
    CHECK(!strcmp(f.way_tags[W_HEIGHT], "height=%f"));
    CHECK(!strcmp(f.poi_tags[T_CITY], "place=city"));
    CHECK(map_file_covers(&f, 30.25, 120.15));
    CHECK(!map_file_covers(&f, 31.25, 120.15));
    CHECK_EQ(map_file_sub(&f, 3)->base, 14);           /* clamped to the only interval */
    /* rejected files */
    CHECK_EQ(map_file_open(&f, mem_read, &m, b.n + 1, hdr_mem, sizeof hdr_mem), MAP_E_CORRUPT);   /* size mismatch */
    CHECK_EQ(map_file_open(&f, mem_read, &m, b.n, hdr_mem, 64), MAP_E_NOMEM);
    b.b[0] = 'M';
    CHECK_EQ(map_file_open(&f, mem_read, &m, b.n, hdr_mem, sizeof hdr_mem), MAP_E_MAGIC);
    free(b.b);
    b = make_file(false, 2);
    m = (mem_file_t){ b.b, b.n };
    CHECK_EQ(map_file_open(&f, mem_read, &m, b.n, hdr_mem, sizeof hdr_mem), MAP_E_VERSION);
    m.fail = true;
    CHECK_EQ(map_file_open(&f, mem_read, &m, b.n, hdr_mem, sizeof hdr_mem), MAP_E_IO);
    free(b.b);
}

static void tiles_for(bool dbg)
{
    buf_t b = make_file(dbg, 5);
    mem_file_t m = { b.b, b.n };
    map_file_t f;
    CHECK_EQ(map_file_open(&f, mem_read, &m, b.n, hdr_mem, sizeof hdr_mem), MAP_OK);
    CHECK_EQ(f.debug, dbg);
    seen_t s;
    memset(&s, 0, sizeof s);
    map_visit_t v = { NULL, v_poi, v_way, &s };
    CHECK_EQ(map_tile_read(&f, &f.sub[0], TX, TY, 14, &v, work_mem, sizeof work_mem), MAP_OK);
    CHECK_EQ(s.pois, 1);
    CHECK_EQ(s.ways, 6);                                   /* way 5 has two blocks: reported twice */
    CHECK(!strcmp(s.poi_name, "西湖"));
    CHECK_EQ(s.poi_elev, -3);
    CHECK(!strcmp(s.way_name[0], "延安路"));
    CHECK_EQ(s.npts[0], 3);
    CHECK_EQ(s.pts[0][4], -9000);
    CHECK_EQ(s.pts[0][5], 22000);
    CHECK_EQ(s.rings[1], 2);                               /* outer ring and hole */
    CHECK_EQ(s.npts[1], 10);
    CHECK_EQ(s.pts[1][4], -8000);
    CHECK_EQ(s.pts[1][5], 8000);
    CHECK(!strcmp(s.way_name[2], "中山路"));
    CHECK(!strcmp(s.way_ref[2], "G104"));
    CHECK(s.label[2]);
    CHECK_EQ(s.lab[0], -6000);
    int32_t dd[] = { -1000, 15000, -5000, 15000, -9000, 15000, -13000, 15000 };   /* double delta decoded */
    for (int k = 0; k < 8; k++) CHECK_EQ(s.pts[2][k], dd[k]);
    CHECK_EQ(s.ntags[3], 2);                               /* the wildcard value was skipped... */
    CHECK_EQ(s.pts[3][3], 3000);                           /* ...so the coordinates after it are right */
    CHECK_EQ(s.pts[4][1], 1000);
    CHECK_EQ(s.pts[5][1], 10000);

    /* zoom table: z12 sees 1 way, z13 sees 2 */
    memset(&s, 0, sizeof s);
    map_tile_read(&f, &f.sub[0], TX, TY, 12, &v, work_mem, sizeof work_mem);
    CHECK_EQ(s.ways, 1);
    memset(&s, 0, sizeof s);
    map_tile_read(&f, &f.sub[0], TX, TY, 13, &v, work_mem, sizeof work_mem);
    CHECK_EQ(s.ways, 2);
    /* language */
    memset(&s, 0, sizeof s);
    v.lang = "en";
    map_tile_read(&f, &f.sub[0], TX, TY, 14, &v, work_mem, sizeof work_mem);
    CHECK(!strcmp(s.poi_name, "West Lake"));
    v.lang = "zh-Hant";
    map_tile_read(&f, &f.sub[0], TX, TY, 14, &v, work_mem, sizeof work_mem);
    CHECK(!strcmp(s.poi_name, "西湖H"));
    v.lang = "fr";                                         /* missing: the default name */
    map_tile_read(&f, &f.sub[0], TX, TY, 14, &v, work_mem, sizeof work_mem);
    CHECK(!strcmp(s.poi_name, "西湖"));
    v.lang = NULL;
    /* empty tile, tile outside the file, too little memory */
    memset(&s, 0, sizeof s);
    CHECK_EQ(map_tile_read(&f, &f.sub[0], TX + 1, TY, 14, &v, work_mem, sizeof work_mem), MAP_OK);
    CHECK_EQ(map_tile_read(&f, &f.sub[0], TX + 5, TY, 14, &v, work_mem, sizeof work_mem), MAP_OK);
    CHECK_EQ(s.ways + s.pois, 0);
    CHECK_EQ(map_tile_read(&f, &f.sub[0], TX, TY, 14, &v, work_mem, 100), MAP_E_NOMEM);
    free(b.b);
}
static void tiles(void) { tiles_for(false); }
static void tiles_debug(void) { tiles_for(true); }

static void corrupt(void)
{
    buf_t b = make_file(false, 5);
    mem_file_t m = { b.b, b.n };
    map_file_t f;
    CHECK_EQ(map_file_open(&f, mem_read, &m, b.n, hdr_mem, sizeof hdr_mem), MAP_OK);
    seen_t s;
    map_visit_t v = { NULL, v_poi, v_way, &s };
    /* a way that claims more bytes than the tile holds */
    size_t tile_at = (size_t)f.sub[0].start + 10;
    b.b[tile_at + 6] = 0xFF;                               /* first way offset beyond the tile */
    b.b[tile_at + 7] = 0x7F;
    CHECK_EQ(map_tile_read(&f, &f.sub[0], TX, TY, 14, &v, work_mem, sizeof work_mem), MAP_E_CORRUPT);
    free(b.b);
    /* every truncation of the tile is caught, never read past the end */
    b = make_file(false, 5);
    for (uint64_t cut = 1; cut < 40; cut++) {
        mem_file_t mm = { b.b, b.n };
        CHECK_EQ(map_file_open(&f, mem_read, &mm, b.n, hdr_mem, sizeof hdr_mem), MAP_OK);
        uint64_t e1 = (f.sub[0].size - cut) | 1ull << 39;    /* the second index entry: where tile 0 ends */
        for (int i = 0; i < 5; i++) b.b[f.sub[0].start + 5 + i] = (uint8_t)(e1 >> (8 * (4 - i)));
        memset(&s, 0, sizeof s);
        CHECK_EQ(map_tile_read(&f, &f.sub[0], TX, TY, 14, &v, work_mem, sizeof work_mem), MAP_E_CORRUPT);
    }
    free(b.b);
}

/* ---- style ---- */

static void style(void)
{
    static map_style_t st;
    char err[128];
    CHECK_EQ(map_style_parse(&st, map_style_default_text, strlen(map_style_default_text), err, sizeof err), 0);
    CHECK(st.n_rules > 10);
    CHECK(st.bg != 0xFF);
    const char *bad1 = "openride-style 1\ncolor bg #FFFFFF\nline highway=primary color=nosuch\n";
    CHECK_EQ(map_style_parse(&st, bad1, strlen(bad1), err, sizeof err), 3);
    CHECK(strstr(err, "nosuch") != NULL);
    const char *bad2 = "style 1\n";
    CHECK_EQ(map_style_parse(&st, bad2, strlen(bad2), err, sizeof err), 1);
    const char *bad3 = "openride-style 2\n";
    CHECK_EQ(map_style_parse(&st, bad3, strlen(bad3), err, sizeof err), 1);
    const char *nobg = "openride-style 1\ncolor sea #0000FF\n";
    CHECK(map_style_parse(&st, nobg, strlen(nobg), err, sizeof err) != 0);
    const char *ok = "# comment\r\nopenride-style 1\r\n  # indented comment\r\ncolor bg #102030 #000000\r\n"
                     "line highway=primary|secondary,!tunnel=yes color=#FF0000 width=12:1,16:5 future=1 zoom=12-\r\n";
    CHECK_EQ(map_style_parse(&st, ok, strlen(ok), err, sizeof err), 0);
    CHECK_EQ(st.n_rules, 1);
    CHECK_EQ(st.rule[0].n_cond, 2);
    CHECK(st.rule[0].cond[1].neg);
    CHECK_EQ(st.rule[0].cond[0].n, 2);
    CHECK_EQ(st.rule[0].zmin, 12);
    CHECK_EQ(st.rule[0].n_width, 2);
    CHECK_EQ(st.day[st.bg], 0x1106);                       /* #102030 in RGB565 */
    const char *dash = "openride-style 1\ncolor bg #FFFFFF\nline railway=rail color=bg dash=6\n";
    CHECK_EQ(map_style_parse(&st, dash, strlen(dash), err, sizeof err), 3);   /* dash needs pairs */
    /* edits from a PC: a UTF-8 byte order mark is fine; nan is not a number; nothing on a line is dropped silently */
    const char *bom = "\xEF\xBB\xBFopenride-style 1\ncolor bg #FFFFFF\n";
    CHECK_EQ(map_style_parse(&st, bom, strlen(bom), err, sizeof err), 0);
    const char *nan_w = "openride-style 1\ncolor bg #FFFFFF\nline highway=primary color=bg width=nan\n";
    CHECK_EQ(map_style_parse(&st, nan_w, strlen(nan_w), err, sizeof err), 3);
    const char *nan_z = "openride-style 1\ncolor bg #FFFFFF\nline highway=primary color=bg zoom=nan-\n";
    CHECK_EQ(map_style_parse(&st, nan_z, strlen(nan_z), err, sizeof err), 3);
    char many[600] = "openride-style 1\ncolor bg #FFFFFF\nline highway=primary color=bg";
    for (int i = 0; i < 23; i++) strcat(many, " a=1");
    strcat(many, " zoom=99\n");                            /* the 27th token is a bad zoom */
    CHECK_EQ(map_style_parse(&st, many, strlen(many), err, sizeof err), 3);
    /* a full pool says so instead of blaming the syntax */
    static char big[MAP_STYLE_POOL * 2 + 64];
    strcpy(big, "openride-style 1\ncolor bg #FFFFFF\n");
    for (int i = 0; i < 40; i++) {
        strcat(big, "line ");
        for (int k = 0; k < 100; k++) strcat(big, "k");
        strcat(big, "=v color=bg\n");
    }
    CHECK(map_style_parse(&st, big, strlen(big), err, sizeof err) > 0);
    CHECK(strstr(err, "样式文件太大") != NULL);
}

/* ---- rendering ---- */

static const char test_style[] =
    "openride-style 1\n"
    "color bg #FFFFFF\ncolor sea #00FFFF\ncolor water #0000FF\ncolor road #FF0000\ncolor text #000000\ncolor halo #FFFFFF\n"
    "area natural=water fill=water\n"
    "line highway=primary color=road width=4\n"
    "line highway=steps color=#00FF00 width=3\n"
    "line highway=primary color=#00FF00 width=9 zoom=17-\n"
    "caption place=city text=name color=text halo=halo priority=90\n";

/* An L-shaped glyph for every character: asymmetric, so a wrong rotation shows. */
static uint8_t L_bmp[12 * 8];
static bool L_glyph(void *ctx, uint32_t cp, map_glyph_t *g)
{
    for (int y = 0; y < 12; y++) for (int x = 0; x < 8; x++) L_bmp[y * 8 + x] = (x < 2 || y >= 10) ? 255 : 0;
    *g = (map_glyph_t){ L_bmp, 8, 12, 8, 1, -12, 10 };
    return true;
}
static const map_font_t L_font = { L_glyph, NULL, 12, 2 };

static uint16_t canvas_px[720 * 720], canvas2_px[720 * 720];
#define RED 0xF800
#define BLUE 0x001F
#define WHITE 0xFFFF
#define BLACK 0x0000

static void to_canvas(const map_view_t *v, int w, int h, double lat, double lon, int *x, int *y)
{
    double k = 6378137.0 * cos(v->lat * M_PI / 180) / v->m_per_px;
    double ym = log(tan(M_PI / 4 + lat * M_PI / 360)), yc = log(tan(M_PI / 4 + v->lat * M_PI / 360));
    *x = (int)floor(w / 2.0 + (lon - v->lon) * M_PI / 180 * k);
    *y = (int)floor(h / 2.0 - (ym - yc) * k);
}

static bool never(void *ctx, uint32_t gen) { (void)ctx; (void)gen; return false; }
static bool gen_is(void *ctx, uint32_t gen) { return *(uint32_t *)ctx == gen; }

static void render(void)
{
    buf_t b = make_file(false, 5);
    mem_file_t m = { b.b, b.n };
    map_file_t f;
    CHECK_EQ(map_file_open(&f, mem_read, &m, b.n, hdr_mem, sizeof hdr_mem), MAP_OK);
    static map_style_t st;
    CHECK_EQ(map_style_parse(&st, test_style, strlen(test_style), NULL, 0), 0);
    static uint8_t bind_mem[4096];
    map_bind_t bind;
    CHECK_EQ(map_bind(&bind, &f, &st, bind_mem, sizeof bind_mem), MAP_OK);
    map_view_t v = { TLAT - 0.009, TLON + 0.011, 4.0f, 0, false, NULL, 7 };
    map_canvas_t c = { canvas_px, 512, 512, 512 };
    map_work_t w = { work_mem, sizeof work_mem, 1 << 20 };
    map_stats_t s;
    CHECK_EQ(map_vec_render(&bind, &v, &L_font, NULL, NULL, &w, &c, &s), MAP_OK);
    CHECK_EQ(s.base_zoom, 14);
    CHECK_EQ(s.tiles_bad, 0);
    int x, y;
    to_canvas(&v, 512, 512, TLAT - 0.009, TLON + 0.005, &x, &y);               /* on way 1 */
    CHECK_EQ(canvas_px[y * 512 + x], RED);
    to_canvas(&v, 512, 512, TLAT - 0.003, TLON + 0.003, &x, &y);               /* water ring */
    CHECK_EQ(canvas_px[y * 512 + x], BLUE);
    to_canvas(&v, 512, 512, TLAT - 0.005, TLON + 0.005, &x, &y);               /* the hole */
    CHECK_EQ(canvas_px[y * 512 + x], WHITE);
    to_canvas(&v, 512, 512, TLAT - 0.015, TLON + 0.002, &x, &y);               /* steps: z14 rule */
    CHECK_EQ(canvas_px[y * 512 + x], 0x07E0);
    to_canvas(&v, 512, 512, TLAT - 0.009, TLON + 0.005, &x, &y);               /* zoom=17- rule not drawn */
    CHECK(canvas_px[(y + 4) * 512 + x] != 0x07E0);
    CHECK(s.labels >= 1);
    /* the empty tile east of it carries the index's all-sea flag: painted sea, the data tile is not */
    map_view_t sea = v;
    sea.lon = map_tx_to_lon(TX + 1, 14);                                        /* canvas centre on the tile edge */
    CHECK_EQ(map_vec_render(&bind, &sea, NULL, NULL, NULL, &w, &c, &s), MAP_OK);
    CHECK_EQ(canvas_px[256 * 512 + 400], 0x07FF);
    CHECK(canvas_px[256 * 512 + 100] != 0x07FF);
    /* a view code that went stale while reading tiles: the render is abandoned (MAPFORMAT §8.3) */
    CHECK_EQ(map_vec_render(&bind, &v, &L_font, never, NULL, &w, &c, &s), MAP_E_STALE);
    uint32_t cur = 7;
    CHECK_EQ(map_vec_render(&bind, &v, &L_font, gen_is, &cur, &w, &c, &s), MAP_OK);
    cur = 8;
    CHECK_EQ(map_vec_render(&bind, &v, &L_font, gen_is, &cur, &w, &c, &s), MAP_E_STALE);
    /* the 320x480 screen's larger canvas */
    map_canvas_t c2 = { canvas_px, 720, 720, 720 };
    CHECK_EQ(map_vec_render(&bind, &v, &L_font, NULL, NULL, &w, &c2, &s), MAP_OK);
    to_canvas(&v, 720, 720, TLAT - 0.003, TLON + 0.003, &x, &y);
    CHECK_EQ(canvas_px[y * 720 + x], BLUE);
    /* too little work memory */
    map_work_t small = { work_mem, 2048, 1024 };
    CHECK_EQ(map_vec_render(&bind, &v, &L_font, NULL, NULL, &small, &c, &s), MAP_E_NOMEM);
    /* read error */
    m.fail = true;
    CHECK_EQ(map_vec_render(&bind, &v, &L_font, NULL, NULL, &w, &c, &s), MAP_E_IO);
    free(b.b);
}

/* Black-pixel bounding box of a w x h image; false when there is none. */
static bool ink_box(const uint16_t *p, int w, int h, int *x0, int *y0, int *bw, int *bh)
{
    int a = w, b = h, c = -1, d = -1;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (p[y * w + x] == BLACK) { if (x < a) a = x; if (x > c) c = x; if (y < b) b = y; if (y > d) d = y; }
    *x0 = a; *y0 = b; *bw = c - a; *bh = d - b;
    return c >= 0;
}

/* The text in q is the text in p, pixel for pixel (upright), moved by (dx, dy) within 1.5 px. */
static void same_text_moved(const uint16_t *p, const uint16_t *q, int w, int h, double dx, double dy)
{
    int x0, y0, bw, bh, x1, y1, cw, ch;
    CHECK(ink_box(p, w, h, &x0, &y0, &bw, &bh));
    CHECK(ink_box(q, w, h, &x1, &y1, &cw, &ch));
    CHECK(bw > 4 && bh > 4);
    CHECK_EQ(cw, bw);
    CHECK_EQ(ch, bh);
    int diff = 0;
    for (int y = 0; y <= bh && ch == bh; y++)
        for (int x = 0; x <= bw && cw == bw; x++)
            diff += (p[(y0 + y) * w + x0 + x] == BLACK) != (q[(y1 + y) * w + x1 + x] == BLACK);
    CHECK_EQ(diff, 0);
    CHECK_NEAR(x1 - x0, dx, 1.5);
    CHECK_NEAR(y1 - y0, dy, 1.5);
}

/* Heading up: the UI turns the canvas by -heading. Labels must come out on screen upright, where their point went. */
static void upright_labels(void)
{
    buf_t b = make_file(false, 5);
    mem_file_t m = { b.b, b.n };
    map_file_t f;
    map_file_open(&f, mem_read, &m, b.n, hdr_mem, sizeof hdr_mem);
    static map_style_t st;
    map_style_parse(&st, test_style, strlen(test_style), NULL, 0);
    static uint8_t bind_mem[4096];
    map_bind_t bind;
    map_bind(&bind, &f, &st, bind_mem, sizeof bind_mem);
    map_work_t w = { work_mem, sizeof work_mem, 1 << 20 };
    double plat = TLAT - 0.012, plon = TLON + 0.006;                          /* the POI, away from roads */
    map_view_t v = { plat - 0.0003, plon + 0.0005, 4.0f, 0, false, NULL, 1 };   /* POI ~12 px west, ~8 px north */
    static uint16_t shown[512 * 512];
    map_canvas_t c0 = { canvas_px, 512, 512, 512 }, c1 = { canvas2_px, 512, 512, 512 };
    CHECK_EQ(map_vec_render(&bind, &v, &L_font, NULL, NULL, &w, &c0, NULL), MAP_OK);
    int x0, y0, bw, bh;
    ink_box(canvas_px, 512, 512, &x0, &y0, &bw, &bh);
    int ix, iy;
    to_canvas(&v, 512, 512, plat, plon, &ix, &iy);
    double px = ix + 0.5 - 256, py = iy + 0.5 - 256;                         /* the POI, from the canvas centre */
    CHECK(px < -6 && py < -4);
    CHECK(x0 < ix && x0 + bw > ix);                                          /* its label is round it */
    for (int rot = 90; rot <= 270; rot += 90) {
        v.rot_deg = (float)rot;
        CHECK_EQ(map_vec_render(&bind, &v, &L_font, NULL, NULL, &w, &c1, NULL), MAP_OK);
        double a = rot * M_PI / 180, cs = cos(a), sn = sin(a);
        for (int y = 0; y < 512; y++)                                       /* what the UI shows (hal_compose) */
            for (int x = 0; x < 512; x++) {
                double ox = x + 0.5 - 256, oy = y + 0.5 - 256;
                int u = (int)floor(cs * ox - sn * oy + 256), vv = (int)floor(sn * ox + cs * oy + 256);
                shown[y * 512 + x] = u >= 0 && vv >= 0 && u < 512 && vv < 512 ? canvas2_px[vv * 512 + u] : WHITE;
            }
        same_text_moved(canvas_px, shown, 512, 512, px * cs + py * sn - px, -px * sn + py * cs - py);
    }
    /* the other way: canvas without labels, labels straight onto the screen after the turn */
    static uint16_t scr0[240 * 296], scr1[240 * 296];
    map_canvas_t s0 = { scr0, 240, 296, 240 }, s1 = { scr1, 240, 296, 240 };
    for (int rot = 0; rot <= 135; rot += 45) {
        v.rot_deg = (float)rot;
        v.gen = 10 + rot;
        CHECK_EQ(map_vec_render(&bind, &v, NULL, NULL, NULL, &w, &c1, NULL), MAP_OK);
        uint16_t *dst = rot ? scr1 : scr0;
        for (int i = 0; i < 240 * 296; i++) dst[i] = WHITE;
        CHECK_EQ(map_vec_labels(&w, &v, &L_font, rot ? &s1 : &s0, 120, 201), MAP_OK);
        double a = rot * M_PI / 180, cs = cos(a), sn = sin(a);
        if (rot) same_text_moved(scr0, scr1, 240, 296, px * cs + py * sn - px, -px * sn + py * cs - py);
    }
    v.gen = 99;                                                            /* not the view that was rendered */
    CHECK_EQ(map_vec_labels(&w, &v, &L_font, &s0, 120, 201), MAP_E_STALE);
    CHECK_EQ(map_vec_render(&bind, &v, NULL, never, NULL, &w, &c1, NULL), MAP_E_STALE);
    CHECK_EQ(map_vec_labels(&w, &v, &L_font, &s0, 120, 201), MAP_E_STALE);  /* an abandoned render leaves nothing */
    free(b.b);
}

/* Every byte of the file flipped a few ways: the decoder, the renderer and the road query answer with an error code or
 * a picture, never read outside the file or overflow (run under the sanitizer build, FIRMWARE §16). */
static bool any_elem(void *ctx, const map_tile_t *t, const map_elem_t *e)
{
    uint32_t n = 0;
    for (uint32_t k = 0; k < e->n_rings; k++) n += e->ring_len[k];
    *(uint32_t *)ctx += n + (e->name ? (uint32_t)strlen(e->name) : 0);   /* touch what the decoder hands out */
    return true;
}

static void flipped(void)
{
    buf_t b = make_file(false, 5);
    static map_style_t st;
    map_style_parse(&st, test_style, strlen(test_style), NULL, 0);
    static uint8_t bind_mem[4096];
    static map_roads_t r;
    static const uint8_t masks[] = { 0x01, 0x40, 0x80, 0xFF };
    int opened = 0;
    for (size_t i = 0; i < b.n; i++)
        for (size_t k = 0; k < sizeof masks; k++) {
            b.b[i] ^= masks[k];
            mem_file_t m = { b.b, b.n };
            map_file_t f;
            int e = map_file_open(&f, mem_read, &m, b.n, hdr_mem, sizeof hdr_mem);
            CHECK(e <= MAP_OK && e >= MAP_E_NOMEM);
            if (e == MAP_OK) {
                opened++;
                uint32_t seen = 0;
                map_visit_t v = { "en", any_elem, any_elem, &seen };
                for (uint32_t tx = TX; tx <= TX + 1; tx++) {
                    e = map_tile_read(&f, &f.sub[0], tx, TY, 14, &v, work_mem, 1 << 16);
                    CHECK(e <= MAP_OK && e >= MAP_E_NOMEM && e != MAP_E_MAGIC && e != MAP_E_VERSION);
                }
                map_bind_t bind;
                if (map_bind(&bind, &f, &st, bind_mem, sizeof bind_mem) == MAP_OK) {
                    map_view_t view = { TLAT - 0.009, TLON + 0.011, 16.0f, 30, false, NULL, 1 };
                    map_canvas_t c = { canvas_px, 128, 128, 128 };
                    map_work_t w = { work_mem, 1 << 20, 1 << 16 };
                    e = map_vec_render(&bind, &view, &L_font, NULL, NULL, &w, &c, NULL);
                    CHECK(e == MAP_OK || e == MAP_E_NOMEM);
                }
                map_roads_init(&r, &f, work_mem, 1 << 20);
                route_t out[MAP_ROADS_MAX];
                CHECK(map_roads_near(&r, (geo_pt_t){ TLAT - 0.009, TLON + 0.005 }, 20, out, MAP_ROADS_MAX) <= MAP_ROADS_MAX);
            }
            b.b[i] ^= masks[k];
        }
    CHECK(opened > 0);
    free(b.b);

    /* coordinates past 32 bits wrap instead of overflowing; the way is just drawn off the canvas */
    EXTRA = 2;
    b = make_file(false, 5);
    EXTRA = 0;
    mem_file_t m = { b.b, b.n };
    map_file_t f;
    CHECK_EQ(map_file_open(&f, mem_read, &m, b.n, hdr_mem, sizeof hdr_mem), MAP_OK);
    uint32_t seen = 0;
    map_visit_t v = { NULL, any_elem, any_elem, &seen };
    CHECK_EQ(map_tile_read(&f, &f.sub[0], TX, TY, 14, &v, work_mem, sizeof work_mem), MAP_OK);
    map_bind_t bind;
    CHECK_EQ(map_bind(&bind, &f, &st, bind_mem, sizeof bind_mem), MAP_OK);
    map_view_t view = { TLAT - 0.009, TLON + 0.004, 1.0f, 0, false, NULL, 1 };   /* the way starts on the canvas */
    map_canvas_t c = { canvas_px, 512, 512, 512 };
    map_work_t w = { work_mem, sizeof work_mem, 1 << 20 };
    CHECK_EQ(map_vec_render(&bind, &view, &L_font, NULL, NULL, &w, &c, NULL), MAP_OK);
    free(b.b);
}

/* ---- roads for fusion ---- */

static void roads(void)
{
    buf_t b = make_file(false, 5);
    mem_file_t m = { b.b, b.n };
    map_file_t f;
    map_file_open(&f, mem_read, &m, b.n, hdr_mem, sizeof hdr_mem);
    static map_roads_t r;
    map_roads_init(&r, &f, work_mem, 1 << 20);
    fusion_roads_fn as_fusion = map_roads_near;            /* what fusion_set_roads takes */
    (void)as_fusion;
    route_t out[MAP_ROADS_MAX];
    geo_pt_t on1 = geo_offset((geo_pt_t){ TLAT - 0.009, TLON + 0.005 }, 5, 0);   /* 5 m north of way 1 */
    size_t n = map_roads_near(&r, on1, 20, out, MAP_ROADS_MAX);
    CHECK_EQ(n, 1);
    geo_match_t gm;
    CHECK_EQ(geo_match(&out[0], on1, &gm), 0);
    CHECK_NEAR(gm.off_m, 5, 0.5);
    CHECK_NEAR(gm.bearing_deg, 90, 1);
    CHECK_EQ(out[0].n, 2);                                 /* the far node (1.6 km) is beyond 3 x radius */
    CHECK_EQ(map_roads_near(&r, on1, 600, out, MAP_ROADS_MAX), 1);
    CHECK_EQ(out[0].n, 3);
    /* the crossing of ways 1 and 3: both, nearest first */
    geo_pt_t x = geo_offset((geo_pt_t){ TLAT - 0.009, TLON + 0.015 }, 8, 3);
    n = map_roads_near(&r, x, 20, out, MAP_ROADS_MAX);
    CHECK_EQ(n, 2);
    geo_match_t a, c;
    geo_match(&out[0], x, &a);
    geo_match(&out[1], x, &c);
    CHECK(a.off_m <= c.off_m);
    CHECK_NEAR(a.off_m, 3, 0.5);
    n = map_roads_near(&r, x, 20, out, 1);                                     /* max respected */
    CHECK_EQ(n, 1);
    /* steps are not a riding road; far from everything gives nothing; outside the file gives nothing */
    CHECK_EQ(map_roads_near(&r, (geo_pt_t){ TLAT - 0.015, TLON + 0.002 }, 20, out, MAP_ROADS_MAX), 0);
    CHECK_EQ(map_roads_near(&r, (geo_pt_t){ TLAT - 0.013, TLON + 0.006 }, 20, out, MAP_ROADS_MAX), 0);
    CHECK_EQ(map_roads_near(&r, (geo_pt_t){ 10, 10 }, 20, out, MAP_ROADS_MAX), 0);
    /* repeated calls round one spot do not read the file again */
    map_roads_near(&r, on1, 20, out, MAP_ROADS_MAX);
    uint32_t reads = r.reads;
    for (int i = 0; i < 5; i++) map_roads_near(&r, geo_offset(on1, 0, i * 3.0), 20, out, MAP_ROADS_MAX);
    CHECK_EQ(r.reads, reads);
    free(b.b);

    /* the same road twice (Mapsforge stores a way in every tile it crosses): one route, the longer piece */
    EXTRA = 1;
    b = make_file(false, 5);
    EXTRA = 0;
    m = (mem_file_t){ b.b, b.n };
    map_file_open(&f, mem_read, &m, b.n, hdr_mem, sizeof hdr_mem);
    map_roads_init(&r, &f, work_mem, 1 << 20);
    n = map_roads_near(&r, on1, 20, out, MAP_ROADS_MAX);
    CHECK_EQ(n, 1);
    CHECK_EQ(out[0].n, 3);
    CHECK_EQ(geo_match(&out[0], on1, &gm), 0);
    CHECK_NEAR(gm.off_m, 5, 0.5);
    free(b.b);
}

/* ---- the real file ---- */

#ifdef _WIN32
#define fseek64 _fseeki64
#define ftell64 _ftelli64
#else
#define fseek64 fseeko
#define ftell64 ftello
#endif
static FILE *real;
static int file_read(void *ctx, uint64_t off, void *buf, uint32_t len)
{
    FILE *fp = ctx;
    if (fseek64(fp, (long long)off, SEEK_SET)) return -1;
    return fread(buf, 1, len, fp) == len ? 0 : -1;
}

static void write_ppm(const char *name, const map_canvas_t *c)
{
    FILE *o = fopen(name, "wb");
    if (!o) return;
    fprintf(o, "P6\n%d %d\n255\n", c->w, c->h);
    for (int i = 0; i < c->w * c->h; i++) {
        uint16_t p = c->px[i];
        uint8_t rgb[3] = { (uint8_t)((p >> 11) << 3), (uint8_t)(((p >> 5) & 63) << 2), (uint8_t)((p & 31) << 3) };
        fwrite(rgb, 1, 3, o);
    }
    fclose(o);
}

typedef struct { uint32_t pois, ways, pts; } count_t;
static bool c_poi(void *ctx, const map_tile_t *t, const map_elem_t *e) { ((count_t *)ctx)->pois++; return true; }
static bool c_way(void *ctx, const map_tile_t *t, const map_elem_t *e)
{
    count_t *c = ctx;
    c->ways++;
    for (uint32_t i = 0; i < e->n_rings; i++) c->pts += e->ring_len[i];
    return true;
}

static int real_file(const char *path, double lat, double lon)
{
    real = fopen(path, "rb");
    if (!real) { printf("SKIP real-data test: %s missing (run firmware/tools/fetch_testmap.sh)\n", path); return 77; }
    fseek64(real, 0, SEEK_END);
    uint64_t size = (uint64_t)ftell64(real);
    static map_file_t f;
    CHECK_EQ(map_file_open(&f, file_read, real, size, hdr_mem, sizeof hdr_mem), MAP_OK);
    CHECK(f.n_sub >= 2);
    /* every tile of every sub-file decodes */
    for (int i = 0; i < f.n_sub; i++) {
        const map_sub_t *s = &f.sub[i];
        count_t cnt = { 0 };
        map_visit_t v = { NULL, c_poi, c_way, &cnt };
        int bad = 0;
        for (uint32_t ty = s->ty0; ty <= s->ty1; ty++)
            for (uint32_t tx = s->tx0; tx <= s->tx1; tx++) bad += map_tile_read(&f, s, tx, ty, s->zmax, &v, work_mem, sizeof work_mem) != MAP_OK;
        CHECK_EQ(bad, 0);
        printf("  sub-file %d (z%d..%d, base %d): %u POIs, %u ways, %u points\n", i, s->zmin, s->zmax, s->base, cnt.pois, cnt.ways, cnt.pts);
        CHECK(cnt.ways > 0);
    }
    /* render the centre of the file */
    static map_style_t st;
    map_style_default(&st);
    static uint8_t bind_mem[1 << 16];
    map_bind_t bind;
    CHECK_EQ(map_bind(&bind, &f, &st, bind_mem, sizeof bind_mem), MAP_OK);
    CHECK(map_file_covers(&f, lat, lon));
    map_work_t w = { work_mem, sizeof work_mem, 2 << 20 };
    float mpps[] = { 1, 2, 4, 16 };
    for (int i = 0; i < 4; i++) {
        for (int big = 0; big < 2; big++) {
            map_canvas_t c = { canvas_px, big ? 720 : 512, big ? 720 : 512, big ? 720 : 512 };
            map_view_t v = { lat, lon, mpps[i], big ? 30.0f : 0, i == 3, NULL, 1 };
            map_stats_t s;
            CHECK_EQ(map_vec_render(&bind, &v, &L_font, NULL, NULL, &w, &c, &s), MAP_OK);
            CHECK_EQ(s.tiles_bad, 0);
            int changed = 0;
            uint16_t bg = (v.night ? st.night : st.day)[st.bg];
            for (int k = 0; k < c.w * c.h; k++) changed += c.px[k] != bg;
            printf("  %g m/px z%.1f %dpx: %u tiles, %u kept of %u ways + %u POIs, %u points, %u labels, %zu KB, %d%% drawn\n",
                   mpps[i], s.zoom, c.w, s.tiles, s.kept, s.ways, s.pois, s.points, s.labels, s.mem_used / 1024,
                   changed * 100 / (c.w * c.h));
            CHECK(changed > c.w * c.h / 20);
            char name[64];
            snprintf(name, sizeof name, "map_real_%gmpp_%d.ppm", mpps[i], c.w);
            write_ppm(name, &c);
        }
    }
    /* features beyond the work memory are dropped and counted; what was kept still draws (MAPFORMAT §7.4) */
    for (size_t room = 8 << 10; room <= 512 << 10; room *= 4) {
        map_work_t tight = { work_mem, (2 << 20) + room, 2 << 20 };
        map_canvas_t c = { canvas_px, 512, 512, 512 };
        map_view_t v = { lat, lon, 16, 0, false, NULL, 1 };
        map_stats_t s;
        CHECK_EQ(map_vec_render(&bind, &v, &L_font, NULL, NULL, &tight, &c, &s), MAP_OK);
        CHECK(s.tiles_bad > 0);
        CHECK(s.kept > 0);
    }
    /* roads near the centre */
    static map_roads_t r;
    map_roads_init(&r, &f, work_mem, 4 << 20);
    route_t out[MAP_ROADS_MAX];
    size_t n = map_roads_near(&r, (geo_pt_t){ lat, lon }, 100, out, MAP_ROADS_MAX);
    printf("  %zu roads within 100 m of the centre\n", n);
    CHECK(n > 0);
    for (size_t i = 0; i < n; i++) {
        geo_match_t gm;
        CHECK_EQ(geo_match(&out[i], (geo_pt_t){ lat, lon }, &gm), 0);
        CHECK(gm.off_m <= 101);
        if (i) { geo_match_t pm; geo_match(&out[i - 1], (geo_pt_t){ lat, lon }, &pm); CHECK(pm.off_m <= gm.off_m + 0.5); }
    }
    fclose(real);
    return 0;
}

int main(int argc, char **argv)
{
    RUN(header);
    RUN(tiles);
    RUN(tiles_debug);
    RUN(corrupt);
    RUN(style);
    RUN(render);
    RUN(upright_labels);
    RUN(roads);
    RUN(flipped);
    if (argc > 3) {   /* FILE LAT LON: a built-up spot in the file */
        int r = real_file(argv[1], atof(argv[2]), atof(argv[3]));
        if (r == 77 && !check_failures) return 77;
    }
    return DONE();
}
