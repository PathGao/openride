/* BLE and ANT+ merge: one source per role, the user's choice, ANT+ over BLE by default, silent sources dropped.
 * ANT+ readings come decoded, as the sensor hub sends them (sensors_feed_reading); BLE ones raw from the 57X's own
 * central or decoded from the hub. */
#include "check.h"
#include "sensors.h"

static const sens_id_t BLE_PM = { SENS_BLE, { 1, 2, 3, 4, 5, 6 } };
static const sens_id_t BLE_HR = { SENS_BLE, { 9, 9, 9, 9, 9, 9 } };

static void ble_power(sensors_t *s, uint16_t w, uint32_t t)
{
    uint8_t d[4] = { 0, 0, (uint8_t)w, (uint8_t)(w >> 8) };
    sensors_feed_ble(s, &BLE_PM, SENS_BLE_POWER, d, 4, t);
}
/* An ANT+ page as the hub hands it over: decoded with the same antp.c. */
static void ant_page(sensors_t *s, const sens_id_t *id, const uint8_t p[8], uint32_t t)
{
    antp_reading_t r;
    CHECK(antp_decode(id->a[2], p, &r));
    sensors_feed_reading(s, id, &r, t);
}
static void ant_power(sensors_t *s, const sens_id_t *id, uint16_t w, uint32_t t)
{
    uint8_t p[8] = { 0x10, 0, 0xFF, 90, 0, 0, (uint8_t)w, (uint8_t)(w >> 8) };
    ant_page(s, id, p, t);
}

static void default_prefers_ant(void)
{
    sensors_t s; snap_sensor_t sn; radar_snap_t rv;
    sensors_init(&s);
    sens_id_t ant = sens_ant_id(4321, 11, 5);
    ble_power(&s, 200, 0);
    sensors_get(&s, 0, &sn, &rv);
    CHECK(sn.present & SNAP_HAS_POWER && sn.power_w == 200);
    ant_power(&s, &ant, 210, 100);                      /* the same meter on ANT+: takes over */
    ble_power(&s, 999, 200);                            /* the BLE side is ignored now */
    sensors_get(&s, 200, &sn, &rv);
    CHECK_EQ(sn.power_w, 210);
    CHECK(sn.present & SNAP_HAS_CADENCE && sn.cadence_rpm == 90);
    /* another ANT+ meter does not steal a live role */
    sens_id_t ant2 = sens_ant_id(7, 11, 5);
    ant_power(&s, &ant2, 500, 300);
    sensors_get(&s, 300, &sn, &rv);
    CHECK_EQ(sn.power_w, 210);
    /* silence: values leave the snapshot (absent, not 0), then the next source may take the role */
    sensors_get(&s, 100 + SENS_STALE_MS, &sn, &rv);
    CHECK(!(sn.present & SNAP_HAS_POWER));
    ble_power(&s, 180, 6000);
    sensors_get(&s, 6000, &sn, &rv);
    CHECK(sn.present & SNAP_HAS_POWER && sn.power_w == 180);
}

static void hr_zero_is_no_reading(void)
{
    sensors_t s; snap_sensor_t sn; radar_snap_t rv;
    sensors_init(&s);
    sens_id_t ant = sens_ant_id(55, 120, 1);
    uint8_t p[8] = { 0, 0, 0, 0, 0, 0, 0, 72 };
    ant_page(&s, &ant, p, 0);
    p[7] = 0;                                           /* strap off the skin */
    ant_page(&s, &ant, p, 1000);
    sensors_get(&s, 1000, &sn, &rv);
    CHECK(sn.present & SNAP_HAS_HR && sn.hr_bpm == 72);
    ant_page(&s, &ant, p, SENS_STALE_MS);
    sensors_get(&s, SENS_STALE_MS, &sn, &rv);
    CHECK(!(sn.present & SNAP_HAS_HR));                 /* absent, never 0 */
    const uint8_t ble0[2] = { 0, 0 };
    sensors_feed_ble(&s, &BLE_HR, SENS_BLE_HR, ble0, 2, SENS_STALE_MS + 1);
    sensors_get(&s, SENS_STALE_MS + 1, &sn, &rv);
    CHECK(!(sn.present & SNAP_HAS_HR));
}

static void user_choice(void)
{
    sensors_t s; snap_sensor_t sn; radar_snap_t rv;
    sensors_init(&s);
    sens_id_t ant = sens_ant_id(4321, 11, 5);
    sensors_choose(&s, SENS_POWER, &BLE_PM);             /* the user picked the BLE side of a dual meter */
    ant_power(&s, &ant, 210, 0);
    sensors_get(&s, 0, &sn, &rv);
    CHECK(!(sn.present & SNAP_HAS_POWER));               /* cadence may still come from it: another role */
    ble_power(&s, 200, 10);
    ant_power(&s, &ant, 210, 20);
    sensors_get(&s, 20, &sn, &rv);
    CHECK_EQ(sn.power_w, 200);
    /* changing the choice drops the old source's value at once */
    sensors_choose(&s, SENS_POWER, &ant);
    sensors_get(&s, 30, &sn, &rv);
    CHECK(!(sn.present & SNAP_HAS_POWER));
    ant_power(&s, &ant, 215, 40);
    sensors_get(&s, 40, &sn, &rv);
    CHECK_EQ(sn.power_w, 215);
}

static void link_down_and_rates(void)
{
    sensors_t s; snap_sensor_t sn; radar_snap_t rv;
    sensors_init(&s);
    sensors_feed_ble(&s, &BLE_HR, SENS_BLE_HR, (const uint8_t[]){ 0, 140 }, 2, 0);
    sensors_get(&s, 0, &sn, &rv);
    CHECK(sn.present & SNAP_HAS_HR && sn.hr_bpm == 140);
    sensors_link_down(&s, &BLE_HR);
    sensors_get(&s, 1, &sn, &rv);
    CHECK(!(sn.present & SNAP_HAS_HR));
    CHECK_EQ(sensors_feed_ble(&s, &BLE_HR, SENS_BLE_HR, (const uint8_t[]){ 0 }, 1, 2), -1);

    /* ANT+ speed sensor: 16-bit counters wrap. 2 revs in 1 s, wheel 2.105 m -> 4.21 m/s */
    sens_id_t spd = sens_ant_id(55, 123, 1);
    uint8_t p1[8] = { 0, 0, 0, 0, 0x00, 0xFC, 0xFF, 0xFF };   /* evt 0xFC00, revs 0xFFFF */
    uint8_t p2[8] = { 0, 0, 0, 0, 0x00, 0x00, 0x01, 0x00 };   /* +1024 ticks, revs 1 (wrapped +2) */
    ant_page(&s, &spd, p1, 0);
    ant_page(&s, &spd, p2, 1000);
    sensors_get(&s, 1000, &sn, &rv);
    CHECK(sn.present & SNAP_HAS_SPEED);
    CHECK_NEAR(sn.wheel_speed_mps, 2 * 2.105 / 1.0, 1e-3);
}

static void radar_roles(void)
{
    sensors_t s; snap_sensor_t sn; radar_snap_t rv;
    sensors_init(&s);
    sens_id_t varia = { SENS_BLE, { 7, 7, 7, 7, 7, 7 } };
    sensors_feed_ble(&s, &varia, SENS_BLE_RADAR_V1, (const uint8_t[]){ 1, 0x81, 80, 0 }, 4, 0);
    sensors_get(&s, 0, &sn, &rv);
    CHECK(rv.connected && rv.n == 1);
    sens_id_t ant = sens_ant_id(99, 40, 1);
    radar_snap_t hub = { true, openride_link_RadarThreat_RADAR_THREAT_FAST, 1,
                         { { 1, openride_link_RadarThreat_RADAR_THREAT_FAST, openride_link_Side_SIDE_LEFT, 250, -1 } } };
    sensors_feed_radar(&s, &ant, &hub, 100);                   /* ANT+ through the hub takes the radar role */
    sensors_get(&s, 100, &sn, &rv);
    CHECK(rv.n == 1 && rv.threat == 2 && rv.car[0].side == openride_link_Side_SIDE_LEFT && rv.car[0].range_dm == 250);
    /* the hub sends a view only when it changes: a quiet one is not stale */
    sensors_get(&s, 100 + 2 * SENS_STALE_MS, &sn, &rv);
    CHECK(rv.connected && rv.n == 1);
    /* the V1 radar cannot take the role back while the hub's is connected */
    sensors_feed_ble(&s, &varia, SENS_BLE_RADAR_V1, (const uint8_t[]){ 2, 0x81, 70, 0 }, 4, 200);
    sensors_get(&s, 200, &sn, &rv);
    CHECK_EQ(rv.car[0].range_dm, 250);
    /* the hub says the radar went silent: the role is free at once */
    radar_snap_t gone = { false };
    sensors_feed_radar(&s, &ant, &gone, 300);
    sensors_get(&s, 300, &sn, &rv);
    CHECK(!rv.connected && rv.n == 0);
    sensors_feed_ble(&s, &varia, SENS_BLE_RADAR_V1, (const uint8_t[]){ 3, 0x81, 60, 0 }, 4, 400);
    sensors_get(&s, 400, &sn, &rv);
    CHECK(rv.connected && rv.n == 1 && rv.car[0].range_dm == 600);
    /* and the hub's source going down ends it too */
    sensors_t s2;
    sensors_init(&s2);
    sensors_feed_radar(&s2, &ant, &hub, 0);
    sensors_link_down(&s2, &ant);
    sensors_get(&s2, 1, &sn, &rv);
    CHECK(!rv.connected);
}

/* Fusion gets one wheel counter: only the speed source's, continuous across a 16-bit wrap and a source change. */
static void wheel_for_fusion(void)
{
    sensors_t s;
    sensors_init(&s);
    sens_id_t csc = { SENS_BLE, { 3 } };
    uint8_t c1[7] = { 0x01, 100, 0, 0, 0, 0x00, 0x04 };      /* wheel revs 100, evt 1024 */
    uint8_t c2[7] = { 0x01, 103, 0, 0, 0, 0x00, 0x08 };      /* +3 revs */
    sensors_feed_ble(&s, &csc, SENS_BLE_CSC, c1, 7, 0);
    CHECK(s.wheel_new);
    CHECK_EQ(s.wheel_cum, 0);                                /* a new source adds nothing on its first reading */
    sensors_feed_ble(&s, &csc, SENS_BLE_CSC, c2, 7, 1000);
    CHECK_EQ(s.wheel_cum, 3);
    CHECK_EQ(s.wheel_evt, 0x0800);
    /* an ANT+ speed sensor takes over: its own counter does not jump the total */
    sens_id_t spd = sens_ant_id(55, 123, 1);
    uint8_t p1[8] = { 0, 0, 0, 0, 0x00, 0xFC, 0xFE, 0xFF };   /* revs 0xFFFE */
    uint8_t p2[8] = { 0, 0, 0, 0, 0x00, 0x00, 0x01, 0x00 };   /* revs 1: +3 across the wrap */
    ant_page(&s, &spd, p1, 1100);
    CHECK_EQ(s.wheel_cum, 3);
    ant_page(&s, &spd, p2, 2100);
    CHECK_EQ(s.wheel_cum, 6);
    /* the CSC is no longer the speed source: its wheel is not counted */
    s.wheel_new = false;
    sensors_feed_ble(&s, &csc, SENS_BLE_CSC, c1, 7, 2200);
    CHECK(!s.wheel_new);
    CHECK_EQ(s.wheel_cum, 6);
}

/* FIRMWARE §7.2 speed order: a power meter's wheel data (1/2048 s) is used only without a speed sensor. */
static void power_meter_wheel_below_speed_sensor(void)
{
    sensors_t s; snap_sensor_t sn; radar_snap_t rv;
    sensors_init(&s);
    sens_id_t csc = { SENS_BLE, { 3 } };
    /* power meter: flags 0x0010 (wheel), 200 W, wheel revs, event time in 1/2048 s */
    uint8_t w1[10] = { 0x10, 0, 200, 0, 10, 0, 0, 0, 0x00, 0x08 };   /* 10 revs at 2048 = 1 s */
    uint8_t w2[10] = { 0x10, 0, 200, 0, 14, 0, 0, 0, 0x00, 0x10 };   /* +4 revs in 1 s */
    sensors_feed_ble(&s, &BLE_PM, SENS_BLE_POWER, w1, 10, 0);
    sensors_feed_ble(&s, &BLE_PM, SENS_BLE_POWER, w2, 10, 1000);
    CHECK_EQ(s.wheel_cum, 4);
    CHECK_EQ((uint16_t)(s.wheel_evt - 0x0400), 0x0400);         /* 1 s in 1/1024 s for fusion */
    sensors_get(&s, 1000, &sn, &rv);
    CHECK_NEAR(sn.wheel_speed_mps, 4 * SENS_WHEEL_M, 0.01);
    /* a speed sensor appears: it takes the role at once, the power meter's wheel no longer counts */
    uint8_t c1[7] = { 0x01, 100, 0, 0, 0, 0x00, 0x04 }, c2[7] = { 0x01, 103, 0, 0, 0, 0x00, 0x08 };
    sensors_feed_ble(&s, &csc, SENS_BLE_CSC, c1, 7, 1100);
    sensors_feed_ble(&s, &BLE_PM, SENS_BLE_POWER, w1, 10, 1200);
    sensors_feed_ble(&s, &csc, SENS_BLE_CSC, c2, 7, 2100);
    CHECK_EQ(s.wheel_cum, 7);
    sensors_feed_ble(&s, &BLE_PM, SENS_BLE_POWER, w2, 10, 2200);   /* and cannot take it back while the CSC talks */
    CHECK_EQ(s.wheel_cum, 7);
}

int main(void)
{
    RUN(power_meter_wheel_below_speed_sensor);
    RUN(default_prefers_ant);
    RUN(hr_zero_is_no_reading);
    RUN(user_choice);
    RUN(link_down_and_rates);
    RUN(radar_roles);
    RUN(wheel_for_fusion);
    return DONE();
}
