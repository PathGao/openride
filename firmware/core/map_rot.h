/* When the map page rotates its cached view again (MAPFORMAT 7.6). Between rotations the cached view is only
 * panned: an arbitrary-angle ePicasso rotation costs about 1.8 us per output pixel on SF32LB52, far too much for
 * every frame. */
#ifndef OPENRIDE_MAP_ROT_H
#define OPENRIDE_MAP_ROT_H
#include <stdbool.h>
#include <stdint.h>

#define MAP_ROT_MIN_MS   1200u   /* at most one turn of the view per this time */
#define MAP_ROT_STEP_DEG 1.0f    /* smaller heading changes do not turn it */

typedef struct {
    bool     baked;
    float    up_deg;             /* bearing that points up in the cached view */
    uint32_t bake_ms;
} map_rot_t;

/* Every frame. source_changed: the cached view no longer matches its source (new raster frame, zoom, colours).
 * out_of_margin: the position moved past the cached view's margin. Either rebuilds at once, at the target bearing.
 * true: build the view again at r->up_deg. */
bool map_rot_step(map_rot_t *r, uint32_t now_ms, float target_up_deg, bool source_changed, bool out_of_margin);
/* The up mode changed (north up / heading up): the next step takes the target at once. */
void map_rot_reset(map_rot_t *r);

#endif
