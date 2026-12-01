/* PROTOCOL §13.14: one continuous seq, lasting events start and end, distance updates by band, resync on connect,
 * and every message fits the 26 bytes the accessories are promised. */
#include <pb_encode.h>
#include "check.h"
#include "event.h"

static event_t e;
static openride_link_RideEvent o[EVENT_MAX_OUT];
static event_in_t in;
static uint32_t last_seq;

static int upd(void)
{
    int n = event_update(&e, &in, o);
    for (int i = 0; i < n; i++) { CHECK_EQ(o[i].seq, last_seq + 1); last_seq = o[i].seq; }
    return n;
}

static void seq_and_lasting(void)
{
    event_init(&e);
    in = (event_in_t){ 0 };
    last_seq = 0;
    CHECK_EQ(upd(), 1);                                     /* the first call tells the recording state */
    CHECK_EQ(o[0].type, openride_link_RideEventType_RIDE_EVENT_RIDE_STATE);
    CHECK_EQ(upd(), 0);                                     /* nothing changed */
    in.ride_state = 1;
    in.turn = true; in.turn_side = 1; in.turn_dist_m = 280;
    CHECK_EQ(upd(), 2);
    CHECK(o[0].type == openride_link_RideEventType_RIDE_EVENT_TURN && o[0].active && o[0].side == 1 && o[0].distance_m == 280);
    in.turn_dist_m = 200;                                   /* same band */
    CHECK_EQ(upd(), 0);
    in.turn_dist_m = 120;
    CHECK_EQ(upd(), 1);
    CHECK(o[0].active && o[0].distance_m == 120);
    in.turn = false;
    CHECK_EQ(upd(), 1);
    CHECK(o[0].type == openride_link_RideEventType_RIDE_EVENT_TURN && !o[0].active);
    in.radar_threat = 1; in.radar_dist_m = 80;
    in.brake = true; in.brake_level = 42;
    CHECK_EQ(upd(), 2);
    in.radar_threat = 2;
    CHECK_EQ(upd(), 1);
    CHECK_EQ(o[0].level, 2);
    in.radar_threat = 0; in.brake = false;
    CHECK_EQ(upd(), 2);
    CHECK(!o[0].active && !o[1].active);
}

static void instant_events(void)
{
    event_init(&e);
    in = (event_in_t){ 0 };
    last_seq = 0;
    upd();
    in.zone = 3; in.zone_kind = 2;
    CHECK_EQ(upd(), 1);
    CHECK(o[0].type == openride_link_RideEventType_RIDE_EVENT_ZONE && o[0].level == 3 && o[0].zone == 2);
    CHECK_EQ(upd(), 0);
    in.shift = 1;
    CHECK_EQ(upd(), 1);
    in.shift = 0;
    CHECK_EQ(upd(), 0);                                     /* no "no advice" message */
    in.shift = 1;
    CHECK_EQ(upd(), 1);
}

/* L4: the turn ends while the phone is away; on reconnect the resync carries the end, then the seq goes on. */
static void resync_after_disconnect(void)
{
    event_init(&e);
    in = (event_in_t){ 0 };
    last_seq = 0;
    in.turn = true; in.turn_side = 2; in.turn_dist_m = 90; in.ride_state = 1;
    upd();
    /* disconnected: the messages of this update reach nobody */
    in.turn = false;
    upd();
    int n = event_resync(&e, o);
    CHECK_EQ(n, 5);
    for (int i = 0; i < n; i++) { CHECK_EQ(o[i].seq, last_seq + 1); last_seq = o[i].seq; }
    CHECK(o[0].type == openride_link_RideEventType_RIDE_EVENT_TURN && !o[0].active);
    CHECK(o[4].type == openride_link_RideEventType_RIDE_EVENT_RIDE_STATE && o[4].level == 1);
    in.off_route = true;
    CHECK_EQ(upd(), 1);
}

static void fits_26_bytes(void)
{
    openride_link_RideEvent m = { UINT32_MAX, openride_link_RideEventType_RIDE_EVENT_RIDE_STATE, true,
                                  openride_link_Side_SIDE_BOTH, UINT32_MAX, UINT32_MAX, openride_link_ZoneKind_ZONE_POWER };
    uint8_t b[64];
    pb_ostream_t s = pb_ostream_from_buffer(b, sizeof b);
    CHECK(pb_encode(&s, openride_link_RideEvent_fields, &m));
    CHECK(s.bytes_written <= 26);
}

int main(void)
{
    RUN(seq_and_lasting); RUN(instant_events); RUN(resync_after_disconnect); RUN(fits_26_bytes);
    return DONE();
}
