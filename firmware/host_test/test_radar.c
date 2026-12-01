/* Radar tracking. V1 notifications follow the layout in pycycling rear_view_radar.py (MIT) and bike-radar-docs
 * PROTOCOL.md: sequence byte, then id (bit 7 present), range m, third byte per car. */
#include <math.h>
#include "check.h"
#include "radar.h"

static void v1_closing_and_threat(void)
{
    radar_t r; radar_view_t v;
    radar_init(&r);
    CHECK_EQ(radar_feed_v1(&r, (const uint8_t[]){ 1, 0x81, 120, 0 }, 4, 0), 0);
    radar_view(&r, 0, &v);
    CHECK(v.connected && v.n == 1 && v.threat == 1 && isnan(v.t[0].closing_mps));
    radar_snap_t sn;
    openride_link_RadarData pb;
    radar_snap(&v, &sn);
    radar_to_pb(&sn, 0, &pb);
    CHECK(pb.targets_count == 1 && pb.targets[0].range_dm == 1200 && !pb.targets[0].has_closing_cm_s);   /* unknown: absent */
    /* 5 m closer per 500 ms = 10 m/s; the average climbs past the fast threshold on the second difference */
    radar_feed_v1(&r, (const uint8_t[]){ 2, 0x81, 115, 0 }, 4, 500);
    radar_view(&r, 500, &v);
    CHECK_NEAR(v.t[0].closing_mps, 10, 1e-3);
    CHECK_EQ(v.threat, 2);
    /* slows to 4 m/s: average (10 + 4) / 2 = 7, still fast (hysteresis 7), then 5.5: approaching */
    radar_feed_v1(&r, (const uint8_t[]){ 3, 0x81, 113, 0 }, 4, 1000);
    radar_view(&r, 1000, &v);
    CHECK_NEAR(v.t[0].closing_mps, 7, 1e-3);
    CHECK_EQ(v.threat, 2);
    radar_feed_v1(&r, (const uint8_t[]){ 4, 0x81, 111, 0 }, 4, 1500);
    radar_view(&r, 1500, &v);
    CHECK_EQ(v.threat, 1);
    /* a second car nearer: sorted near to far; an entry without the present bit is skipped */
    radar_feed_v1(&r, (const uint8_t[]){ 5, 0x81, 110, 0, 0x02, 9, 0, 0x83, 40, 0 }, 10, 2000);
    radar_view(&r, 2000, &v);
    CHECK(v.n == 2 && v.t[0].id == 3 && v.t[1].id == 1);
    /* two frames 20 ms apart: no difference taken, the estimate stays */
    float c = v.t[1].closing_mps;
    radar_feed_v1(&r, (const uint8_t[]){ 6, 0x81, 109, 0 }, 4, 2020);
    radar_view(&r, 2020, &v);
    CHECK_NEAR(v.t[0].closing_mps, c, 1e-4);
    /* heartbeat: no cars */
    radar_feed_v1(&r, (const uint8_t[]){ 7 }, 1, 2100);
    radar_view(&r, 2100, &v);
    CHECK(v.connected && v.n == 0 && v.threat == 0);
    CHECK_EQ(radar_feed_v1(&r, (const uint8_t[]){ 8, 0x81 }, 2, 2200), -1);
    /* silence: disconnected */
    radar_view(&r, 2100 + RADAR_LOST_MS, &v);
    CHECK(!v.connected && v.n == 0);
}

static void ant_slots(void)
{
    radar_t r; radar_view_t v;
    radar_init(&r);
    antp_radar_page_t a = { .has = true, .first = 0, .t = { { 1, 2, 60, 6 }, { 2, 1, 20, 15 } } };
    antp_radar_page_t b = { .has = true, .first = 4, .t = { { 1, 0, 100, 3 } } };
    radar_feed_ant(&r, &a, 0);
    radar_feed_ant(&r, &b, 250);
    radar_view(&r, 250, &v);
    CHECK(v.n == 3 && v.threat == 2);
    CHECK(v.t[0].id == 2 && v.t[0].side == openride_link_Side_SIDE_RIGHT);   /* ANT+ 1 = right */
    CHECK(v.t[1].id == 1 && v.t[1].side == openride_link_Side_SIDE_LEFT);
    CHECK_EQ(v.t[2].id, 5);
    /* page 49 stops coming: its slots expire, page 48 keeps the radar connected */
    radar_feed_ant(&r, &a, 2000);
    radar_view(&r, 2250 + 1, &v);
    CHECK_EQ(v.n, 2);
    radar_snap_t sn;
    radar_snap(&v, &sn);
    openride_link_RadarData pb;
    radar_to_pb(&sn, 123, &pb);
    CHECK(pb.connected && pb.threat == 2 && pb.targets_count == 2 && pb.targets[0].range_dm == 200 &&
          pb.targets[0].has_closing_cm_s && pb.targets[0].closing_cm_s == 1500);
}

int main(void)
{
    RUN(v1_closing_and_threat);
    RUN(ant_slots);
    return DONE();
}
