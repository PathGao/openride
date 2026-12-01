/* Hub link framing and message codec, both directions (docs/SENSOR-HUB.md §3.1). The CRC check value 0x29B1 for
 * "123456789" is the published CRC-16/CCITT-FALSE catalogue value. */
#include <string.h>
#include "check.h"
#include "hub_client.h"
#include "hub_frame.h"
#include "hub_wire.h"

static int feed(hub_rx_t *r, const uint8_t *b, size_t n)
{
    int got = 0;
    for (size_t i = 0; i < n; i++) got += hub_rx_byte(r, b[i]);
    return got;
}

static void crc(void)
{
    CHECK_EQ(hub_crc16(0xFFFF, (const uint8_t *)"123456789", 9), 0x29B1);
}

static void framing(void)
{
    uint8_t f[32];
    CHECK_EQ(hub_frame_encode(HUB_FRAME_MSG, (const uint8_t *)"\x12\x00", 2, f, sizeof f), 9);
    uint16_t c = hub_crc16(0xFFFF, (const uint8_t *)"\x01\x02\x00\x12\x00", 5);
    const uint8_t want[] = { 0xA5, 0x5A, 0x01, 0x02, 0x00, 0x12, 0x00, (uint8_t)c, (uint8_t)(c >> 8) };
    CHECK(!memcmp(f, want, sizeof want));
    CHECK_EQ(hub_frame_encode(HUB_FRAME_MSG, f, 2, f, 8), 0);           /* cap too small */
    CHECK_EQ(hub_frame_encode(HUB_FRAME_MSG, f, HUB_FRAME_MAX + 1, f, 4096), 0);

    static hub_rx_t r;
    hub_rx_init(&r);
    CHECK_EQ(feed(&r, want, sizeof want), 1);
    CHECK(r.type == HUB_FRAME_MSG && r.len == 2 && r.buf[0] == 0x12);

    /* noise, A5 A5 5A (sync found late), a corrupted frame, then a good one: one frame, one counted bad */
    uint8_t mix[64];
    size_t n = 0;
    mix[n++] = 0x00; mix[n++] = 0xA5;
    memcpy(mix + n, want, sizeof want); mix[n + 6] ^= 0x40; n += sizeof want;
    memcpy(mix + n, want, sizeof want); n += sizeof want;
    hub_rx_init(&r);
    CHECK_EQ(feed(&r, mix, n), 1);
    CHECK_EQ(r.bad, 1);

    /* an oversize length is dropped at once, the next frame still decodes */
    const uint8_t big[] = { 0xA5, 0x5A, 0x01, 0xFF, 0xFF };
    hub_rx_init(&r);
    CHECK_EQ(feed(&r, big, sizeof big), 0);
    CHECK_EQ(r.bad, 1);
    CHECK_EQ(feed(&r, want, sizeof want), 1);

    /* empty payload */
    CHECK_EQ(hub_frame_encode(HUB_FRAME_BOOT, NULL, 0, f, sizeof f), 7);
    hub_rx_init(&r);
    CHECK_EQ(feed(&r, f, 7), 1);
    CHECK(r.type == HUB_FRAME_BOOT && r.len == 0);
}

/* Largest MainMsg (12 sensors with bonds) fits a frame and survives the round trip. */
static void main_roundtrip(void)
{
    static openride_hub_MainMsg m, back;
    m = (openride_hub_MainMsg)openride_hub_MainMsg_init_zero;
    m.req = 77;
    m.which_body = openride_hub_MainMsg_set_sensors_tag;
    m.body.set_sensors.sensors_count = 12;
    for (int i = 0; i < 12; i++) {
        openride_hub_WantedSensor *w = &m.body.set_sensors.sensors[i];
        w->has_id = true;
        w->id.transport = openride_link_SensorTransport_SENSOR_TRANSPORT_BLE;
        w->id.address.size = 6;
        memset(w->id.address.bytes, 0xF0 + i, 6);
        w->id.ble_random = true;
        w->type = openride_link_SensorType_SENSOR_POWER;
        w->ble_bond.size = 32;
        memset(w->ble_bond.bytes, 0xEE, 32);
    }
    static uint8_t f[HUB_WIRE_MAX];
    size_t n = hub_wire_main(&m, f, sizeof f);
    CHECK(n > 0 && n <= HUB_WIRE_MAX);
    static hub_rx_t r;
    hub_rx_init(&r);
    CHECK_EQ(feed(&r, f, n), 1);
    CHECK(hub_wire_read_main(r.buf, r.len, &back));
    CHECK_EQ(back.req, 77);
    CHECK_EQ(back.body.set_sensors.sensors_count, 12);
    CHECK_EQ(back.body.set_sensors.sensors[11].id.address.bytes[0], 0xFB);
}

static hub_ev_t last;
static int n_ev;
static void on_ev(void *ctx, const hub_ev_t *e) { (void)ctx; last = *e; n_ev++; }

/* Hub -> main: a reading and a radar view become core structures; a frame of another type and a payload that does
 * not decode are counted, not reported. */
static void client_decode(void)
{
    hub_client_t c;
    hub_client_init(&c);
    openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
    m.which_body = openride_hub_HubMsg_reading_tag;
    m.body.reading.has_id = true;
    m.body.reading.id.transport = openride_link_SensorTransport_SENSOR_TRANSPORT_ANT;
    m.body.reading.id.ant_device_number = 0x1234;
    m.body.reading.id.ant_device_type = 121;
    m.body.reading.id.ant_transmission_type = 1;
    m.body.reading.has_wheel_revs = true;
    m.body.reading.wheel_revs = 65535;
    m.body.reading.wheel_evt = 1024;
    m.body.reading.has_crank_revs = true;
    m.body.reading.crank_revs = 9;
    m.body.reading.crank_evt = 2048;
    uint8_t f[HUB_WIRE_MAX];
    size_t n = hub_wire_hub(&m, f, sizeof f);
    n_ev = 0;
    hub_client_feed(&c, f, n, on_ev, NULL);
    CHECK_EQ(n_ev, 1);
    CHECK_EQ(last.kind, HUB_EV_READING);
    sens_id_t want = sens_ant_id(0x1234, 121, 1);
    CHECK(!memcmp(&last.sensor.id, &want, sizeof want));
    CHECK(last.u.reading.r.m.has_wheel && last.u.reading.r.m.wheel_revs == 65535 && last.u.reading.r.m.wheel_evt == 1024);
    CHECK(last.u.reading.r.m.has_crank && last.u.reading.r.m.crank_revs == 9);
    CHECK(!last.u.reading.r.has_hr && !last.u.reading.r.has_power);

    m = (openride_hub_HubMsg)openride_hub_HubMsg_init_zero;
    m.which_body = openride_hub_HubMsg_radar_tag;
    m.body.radar.connected = true;
    m.body.radar.threat = openride_link_RadarThreat_RADAR_THREAT_FAST;
    m.body.radar.cars_count = 2;
    m.body.radar.cars[0] = (openride_hub_RadarCar){ 3, openride_link_RadarThreat_RADAR_THREAT_FAST, openride_link_Side_SIDE_LEFT, 250, true, 900 };
    m.body.radar.cars[1] = (openride_hub_RadarCar){ 4, openride_link_RadarThreat_RADAR_THREAT_APPROACHING, 0, 800, false, 0 };
    n = hub_wire_hub(&m, f, sizeof f);
    hub_client_feed(&c, f, n, on_ev, NULL);
    CHECK_EQ(last.kind, HUB_EV_RADAR);
    CHECK(last.u.radar.snap.connected && last.u.radar.snap.n == 2 && last.u.radar.snap.threat == 2);
    CHECK(last.u.radar.snap.car[0].closing_cm_s == 900 && last.u.radar.snap.car[1].closing_cm_s == -1);
    CHECK_EQ(last.u.radar.snap.car[0].side, openride_link_Side_SIDE_LEFT);

    int before = n_ev;
    uint8_t junk[] = { 0x08 };                    /* field 1 varint with no value: does not decode */
    n = hub_frame_encode(HUB_FRAME_MSG, junk, 1, f, sizeof f);
    hub_client_feed(&c, f, n, on_ev, NULL);
    n = hub_frame_encode(HUB_FRAME_BOOT, junk, 1, f, sizeof f);
    hub_client_feed(&c, f, n, on_ev, NULL);
    CHECK_EQ(n_ev, before);
    CHECK_EQ(c.undecodable, 1);
    CHECK_EQ(c.skipped, 1);
}

/* Main -> hub: every encoder decodes to the body it names. */
static void client_encode(void)
{
    uint8_t f[HUB_WIRE_MAX];
    static hub_rx_t r;
    openride_hub_MainMsg m;
    const uint8_t key[8] = { 9, 8, 7, 6, 5, 4, 3, 2 };
    hub_sensor_ref_t s = { .id = { SENS_BLE, { 1, 2, 3, 4, 5, 6 } }, .ble_random = true,
                           .type = openride_link_SensorType_SENSOR_HEART_RATE };
    size_t n;

    n = hub_client_get_info(1, f, sizeof f);
    hub_rx_init(&r); CHECK_EQ(feed(&r, f, n), 1);
    CHECK(hub_wire_read_main(r.buf, r.len, &m) && m.which_body == openride_hub_MainMsg_get_info_tag && m.req == 1);
    CHECK_EQ(m.body.get_info.proto_version, HUB_PROTO_VERSION);

    n = hub_client_set_ant_key(2, key, f, sizeof f);
    hub_rx_init(&r); CHECK_EQ(feed(&r, f, n), 1);
    CHECK(hub_wire_read_main(r.buf, r.len, &m) && m.which_body == openride_hub_MainMsg_set_ant_key_tag);
    CHECK(!memcmp(m.body.set_ant_key.key, key, 8));

    n = hub_client_scan(3, true, true, false, 30, f, sizeof f);
    hub_rx_init(&r); CHECK_EQ(feed(&r, f, n), 1);
    CHECK(hub_wire_read_main(r.buf, r.len, &m) && m.which_body == openride_hub_MainMsg_scan_start_tag);
    CHECK(m.body.scan_start.ant && !m.body.scan_start.ble && m.body.scan_start.timeout_s == 30);

    n = hub_client_set_sensors(4, &s, 1, f, sizeof f);
    hub_rx_init(&r); CHECK_EQ(feed(&r, f, n), 1);
    CHECK(hub_wire_read_main(r.buf, r.len, &m) && m.which_body == openride_hub_MainMsg_set_sensors_tag);
    hub_sensor_ref_t back = hub_client_from_pb(&m.body.set_sensors.sensors[0].id, m.body.set_sensors.sensors[0].type);
    CHECK(!memcmp(&back.id, &s.id, sizeof s.id) && back.ble_random && back.type == s.type);
    CHECK_EQ(hub_client_set_sensors(4, &s, 13, f, sizeof f), 0);

    n = hub_client_power(5, openride_hub_PowerMode_POWER_IDLE, f, sizeof f);
    hub_rx_init(&r); CHECK_EQ(feed(&r, f, n), 1);
    CHECK(hub_wire_read_main(r.buf, r.len, &m) && m.body.power.mode == openride_hub_PowerMode_POWER_IDLE);
}

int main(void)
{
    RUN(crc);
    RUN(framing);
    RUN(main_roundtrip);
    RUN(client_decode);
    RUN(client_encode);
    return DONE();
}
