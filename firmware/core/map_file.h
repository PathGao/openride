/* Mapsforge binary map file (.map, format versions 3 to 5), decoder only (MAPFORMAT §3).
 * Written from the public specification (mapsforge docs/Specification-Binary-Map-File.md); no mapsforge code.
 * All reads go through map_read_fn, so the same code runs on FatFs, stdio and test buffers. */
#ifndef OPENRIDE_MAP_FILE_H
#define OPENRIDE_MAP_FILE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Read len bytes at off. 0 on success, negative on an I/O error or a short read. */
typedef int (*map_read_fn)(void *ctx, uint64_t off, void *buf, uint32_t len);

enum {
    MAP_OK = 0,
    MAP_E_IO = -1,       /* read failed */
    MAP_E_MAGIC = -2,    /* not a mapsforge file */
    MAP_E_VERSION = -3,  /* file version outside 3..5 */
    MAP_E_CORRUPT = -4,  /* a field points outside the file or the tile, or a count is impossible */
    MAP_E_NOMEM = -5,    /* the caller's memory is too small */
    MAP_E_STALE = -6,    /* map_vec: the view changed while rendering */
};

#define MAP_VERSION_MIN 3
#define MAP_VERSION_MAX 5
#define MAP_SUB_MAX 8      /* zoom intervals; the default writer makes 3 */
#define MAP_TAGS_MAX 15    /* the special byte keeps 4 bits for the tag count */

typedef struct {
    uint8_t base, zmin, zmax;
    uint64_t start, size;          /* absolute offset and length of the sub-file */
    uint32_t tx0, ty0, tx1, ty1;   /* tiles at the base zoom that cover the bounding box, inclusive */
} map_sub_t;

typedef struct {
    map_read_fn read;
    void *rctx;
    uint32_t version;
    uint64_t file_size;
    int64_t created_ms;
    int32_t min_lat, min_lon, max_lat, max_lon;   /* microdegrees */
    uint16_t tile_px;
    bool debug;                    /* signatures before the index, tiles, POIs and ways */
    bool has_start;
    int32_t start_lat, start_lon;
    char lang[48];                 /* writer's preferred languages, "" when absent */
    uint16_t n_poi_tags, n_way_tags;
    const char **poi_tags, **way_tags;   /* "key=value", NUL-terminated, in the caller's memory */
    uint8_t n_sub;
    map_sub_t sub[MAP_SUB_MAX];
} map_file_t;

/* Reads and checks the header: magic, version, declared size against file_size (pass 0 to skip), sub-file
 * ranges inside the file. Tag strings go into mem; map_file_header_mem tells how much is enough. */
int map_file_open(map_file_t *f, map_read_fn read, void *rctx, uint64_t file_size, void *mem, size_t mem_len);
/* Header size in bytes, or a negative MAP_E_*. map_file_open needs mem_len >= 2 x this + 64. */
int64_t map_file_header_mem(map_read_fn read, void *rctx);

bool map_file_covers(const map_file_t *f, double lat, double lon);
/* Sub-file that holds zoom z, clamped to the file's range. */
const map_sub_t *map_file_sub(const map_file_t *f, int z);

/* Web Mercator tile helpers (256-px tiles; the tile pixel size does not change tile numbers). */
uint32_t map_lon_to_tx(double lon, int z);
uint32_t map_lat_to_ty(double lat, int z);
double map_tx_to_lon(double tx, int z);
double map_ty_to_lat(double ty, int z);

/* One decoded element. Coordinates are microdegree offsets from the tile's top-left corner (lat, lon pairs);
 * add tile_lat / tile_lon of map_tile_t for absolute degrees. */
typedef struct {
    uint8_t layer;                 /* OSM layer + 5, 0..15 */
    uint8_t n_tags;
    uint16_t tag[MAP_TAGS_MAX];    /* ids into poi_tags or way_tags */
    const char *name, *house, *ref;   /* NULL when absent; name already localised */
    int32_t elevation;             /* POI only, valid when has_elev */
    bool has_elev;
    bool has_label;                /* way only: label position, offset from the first node */
    int32_t label_dlat, label_dlon;
    uint16_t subtiles;             /* way only: 4x4 sub-tile bitmap at base zoom + 2 */
    /* POI: 1 point. Way: one data block (an outer ring and inner rings); a way with several blocks is
     * reported once per block with the same properties. */
    uint32_t n_rings;
    const uint32_t *ring_len;      /* points per ring */
    const int32_t *pts;            /* all rings back to back, lat then lon */
} map_elem_t;

typedef struct {
    double tile_lat, tile_lon;     /* top-left corner, degrees */
    uint32_t tx, ty;
    uint8_t zoom;                  /* base zoom of the sub-file */
} map_tile_t;

/* Return false to stop the tile early. */
typedef bool (*map_poi_fn)(void *ctx, const map_tile_t *t, const map_elem_t *e);
typedef bool (*map_way_fn)(void *ctx, const map_tile_t *t, const map_elem_t *e);

typedef struct {
    const char *lang;              /* name language, NULL = the default name (OSM name=) */
    map_poi_fn poi;                /* NULL skips POIs without decoding them */
    map_way_fn way;
    void *ctx;
} map_visit_t;

/* Index entry of tile (tx, ty) of sub-file s: offset and length inside the sub-file, and the all-sea flag. A tile
 * outside the sub-file is empty. MAP_OK, MAP_E_IO or MAP_E_CORRUPT. */
int map_tile_index(const map_file_t *f, const map_sub_t *s, uint32_t tx, uint32_t ty, uint64_t *off, uint64_t *len,
                   bool *water);
/* Reads tile (tx, ty) of sub-file s and calls the visitors for the POIs and ways that show at zoom z.
 * mem holds the raw tile and the decoded points of one element at a time. Returns MAP_OK (an empty tile or
 * a tile outside the sub-file is OK), MAP_E_IO, MAP_E_CORRUPT or MAP_E_NOMEM. */
int map_tile_read(const map_file_t *f, const map_sub_t *s, uint32_t tx, uint32_t ty, int z, const map_visit_t *v,
                  void *mem, size_t mem_len);

#endif
