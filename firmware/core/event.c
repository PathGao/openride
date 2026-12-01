#include "event.h"
#include <string.h>

void event_init(event_t *e) { memset(e, 0, sizeof *e); }

static void put(event_t *e, openride_link_RideEvent *o, int *n, openride_link_RideEventType t, bool active,
                uint8_t side, uint32_t dist, uint32_t level, uint8_t zone)
{
    o[*n] = (openride_link_RideEvent){ ++e->seq, t, active, (openride_link_Side)side, dist, level, (openride_link_ZoneKind)zone };
    (*n)++;
}

/* Distance updates only when the band changes, so a moving rider does not flood a 1 Mbit link to a tail light. */
static int turn_band(uint32_t d) { return d > 300 ? 0 : d > 150 ? 1 : d > 50 ? 2 : d > 20 ? 3 : 4; }

static void lasting(event_t *e, const event_in_t *in, openride_link_RideEvent *o, int *n, bool force)
{
    const event_in_t *l = &e->last;
    if (force || in->turn != l->turn || (in->turn && (in->turn_side != l->turn_side || turn_band(in->turn_dist_m) != turn_band(l->turn_dist_m))))
        put(e, o, n, openride_link_RideEventType_RIDE_EVENT_TURN, in->turn, in->turn ? in->turn_side : 0, in->turn ? in->turn_dist_m : 0, 0, 0);
    if (force || in->off_route != l->off_route)
        put(e, o, n, openride_link_RideEventType_RIDE_EVENT_OFF_ROUTE, in->off_route, 0, 0, 0, 0);
    bool r = in->radar_threat != 0, lr = l->radar_threat != 0;
    if (force || r != lr || (r && (in->radar_threat != l->radar_threat || in->radar_side != l->radar_side ||
                                   in->radar_dist_m / 20 != l->radar_dist_m / 20)))
        put(e, o, n, openride_link_RideEventType_RIDE_EVENT_RADAR, r, r ? in->radar_side : 0, r ? in->radar_dist_m : 0, in->radar_threat, 0);
    if (force || in->brake != l->brake)
        put(e, o, n, openride_link_RideEventType_RIDE_EVENT_BRAKE, in->brake, 0, 0, in->brake ? in->brake_level : 0, 0);
}

int event_update(event_t *e, const event_in_t *in, openride_link_RideEvent out[EVENT_MAX_OUT])
{
    int n = 0;
    lasting(e, in, out, &n, false);
    if (in->zone && (in->zone != e->last.zone || in->zone_kind != e->last.zone_kind))
        put(e, out, &n, openride_link_RideEventType_RIDE_EVENT_ZONE, true, 0, 0, in->zone, in->zone_kind);
    if (in->shift && in->shift != e->last.shift)
        put(e, out, &n, openride_link_RideEventType_RIDE_EVENT_SHIFT, true, 0, 0, in->shift, 0);
    if (in->ride_state != e->last.ride_state || !e->started)
        put(e, out, &n, openride_link_RideEventType_RIDE_EVENT_RIDE_STATE, true, 0, 0, in->ride_state, 0);
    e->started = true;
    e->last = *in;
    return n;
}

int event_resync(event_t *e, openride_link_RideEvent out[EVENT_MAX_OUT])
{
    int n = 0;
    lasting(e, &e->last, out, &n, true);
    put(e, out, &n, openride_link_RideEventType_RIDE_EVENT_RIDE_STATE, true, 0, 0, e->last.ride_state, 0);
    return n;
}
