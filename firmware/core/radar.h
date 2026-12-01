/* Rear radar (research/radar.md, PROTOCOL §13.7): ANT+ Bike Radar pages and the Garmin Varia BLE V1 stream
 * (service 6a4e3200-…, characteristic 6a4e3203-…) into one list of tracked cars, near to far.
 *
 * V1 layout (A: pycycling rear_view_radar.py, MIT; bike-radar-docs PROTOCOL.md): 1 byte sequence, then 3 bytes per
 * car: track id (bit 7 = present), range in m, a third byte whose meaning is open (older sources: km/h). The third
 * byte is not used: closing speed is the range drop between frames of the same track. V1 gives no threat level,
 * so it is derived from the closing speed (RADAR_FAST_MPS, a proposal).
 * ANT+ gives slots 1-8 instead of track ids, the threat, the side and the closing speed. */
#ifndef OPENRIDE_RADAR_H
#define OPENRIDE_RADAR_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "antp.h"
#include "proto/openride/link/live.pb.h"

#define RADAR_MAX 8
#define RADAR_LOST_MS 3000        /* no frame for this long: radar disconnected, no targets */
#define RADAR_SLOT_MS 2000        /* an ANT+ slot not refreshed for this long is empty */
#define RADAR_FAST_MPS 9.0f       /* V1: closing faster than ~32 km/h is a fast approach (proposal) */

typedef struct {
    uint8_t id, threat, side;     /* RadarThreat, Side (proto values) */
    float range_m;
    float closing_mps;            /* NaN: unknown */
    uint32_t seen_ms;
} radar_target_t;

typedef struct {
    bool connected;
    uint32_t last_ms;
    radar_target_t t[RADAR_MAX];  /* by slot (ANT+) or in arrival order (V1) */
    int n;
} radar_t;

typedef struct {
    bool connected;
    uint8_t threat;               /* highest of all targets */
    uint8_t n;
    radar_target_t t[RADAR_MAX];  /* near to far */
} radar_view_t;

void radar_init(radar_t *r);
/* -1 for a malformed V1 notification. */
int radar_feed_v1(radar_t *r, const uint8_t *d, size_t n, uint32_t now_ms);
void radar_feed_ant(radar_t *r, const antp_radar_page_t *p, uint32_t now_ms);
void radar_disconnect(radar_t *r);
/* Expire old slots and a silent radar, then the sorted view. */
void radar_view(radar_t *r, uint32_t now_ms, radar_view_t *v);
/* The view in a snapshot slot (sensors publishes it; ui and ble read it). closing_cm_s -1: unknown or receding. */
typedef struct { uint8_t id, threat, side; uint16_t range_dm; int16_t closing_cm_s; } radar_car_t;
typedef struct { bool connected; uint8_t threat, n; radar_car_t car[RADAR_MAX]; } radar_snap_t;
void radar_snap(const radar_view_t *v, radar_snap_t *s);
void radar_to_pb(const radar_snap_t *s, uint64_t utc_ms, openride_link_RadarData *pb);

#endif
