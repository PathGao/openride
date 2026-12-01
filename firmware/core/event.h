/* Accessory events, PROTOCOL §13.14: the ride's state in, RideEvent messages out, numbered with one seq for every
 * receiver. Lasting events (turn, off route, radar, brake) go out as a start and a guaranteed end; on a (re)connect
 * event_resync sends the current state of each, so an end missed while disconnected is not lost.
 * The ble thread is the only caller (FIRMWARE §3.2: it owns RideEvent.seq). */
#ifndef OPENRIDE_EVENT_H
#define OPENRIDE_EVENT_H
#include <stdbool.h>
#include <stdint.h>
#include "proto/openride/link/event.pb.h"

typedef struct {
    bool turn; uint8_t turn_side; uint32_t turn_dist_m;   /* Side; the next maneuver within the warning distance */
    bool off_route;
    uint8_t radar_threat, radar_side; uint32_t radar_dist_m;   /* RadarThreat of the nearest target */
    bool brake; uint32_t brake_level;
    uint8_t zone; uint8_t zone_kind;                      /* zone number from 1, ZoneKind; 0 = none */
    uint8_t shift;                                        /* ShiftDirection */
    uint8_t ride_state;                                   /* RecordingState */
} event_in_t;

#define EVENT_MAX_OUT 8

typedef struct {
    uint32_t seq;
    event_in_t last;                                      /* what the receivers were last told */
    bool started;
} event_t;

void event_init(event_t *e);
/* Compare with what was sent; fill out[] with the new messages. Returns how many. */
int event_update(event_t *e, const event_in_t *in, openride_link_RideEvent out[EVENT_MAX_OUT]);
/* A receiver (re)connected: the current state of the lasting events and the recording state. */
int event_resync(event_t *e, openride_link_RideEvent out[EVENT_MAX_OUT]);

#endif
