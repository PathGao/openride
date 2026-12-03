#include "map_rot.h"
#include <math.h>

static float wrap180(float d)
{
    d = fmodf(d, 360.0f);
    if (d > 180.0f) d -= 360.0f;
    if (d < -180.0f) d += 360.0f;
    return d;
}

bool map_rot_step(map_rot_t *r, uint32_t now_ms, float target_up_deg, bool source_changed, bool out_of_margin)
{
    bool due = !r->baked || now_ms - r->bake_ms >= MAP_ROT_MIN_MS;
    bool turned = fabsf(wrap180(target_up_deg - r->up_deg)) >= MAP_ROT_STEP_DEG;
    if (r->baked && !source_changed && !out_of_margin && !(turned && due)) return false;
    r->up_deg = target_up_deg;          /* any rebuild rotates, so it may as well turn */
    r->baked = true;
    r->bake_ms = now_ms;
    return true;
}

void map_rot_reset(map_rot_t *r) { r->baked = false; }
