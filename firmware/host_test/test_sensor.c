/* BLE sensor characteristics (FIRMWARE §8.1): parsing per the Bluetooth SIG layouts, rates across counter wrap. */
#include "check.h"
#include "sensor.h"

static void heart_rate(void)
{
    uint16_t bpm = 0;
    CHECK(sensor_parse_hr((uint8_t[]){ 0x00, 72 }, 2, &bpm) == 0 && bpm == 72);
    CHECK(sensor_parse_hr((uint8_t[]){ 0x01, 0x2C, 0x01 }, 3, &bpm) == 0 && bpm == 300);
    CHECK_EQ(sensor_parse_hr((uint8_t[]){ 0x01, 0x2C }, 2, &bpm), -1);
    CHECK_EQ(sensor_parse_hr((uint8_t[]){ 0x00 }, 1, &bpm), -1);
}

static void csc(void)
{
    sensor_meas_t m;
    const uint8_t both[] = { 0x03, 0x10, 0x27, 0, 0, 0x00, 0x04, 0x05, 0x00, 0x00, 0x08 };
    CHECK(sensor_parse_csc(both, sizeof both, &m) == 0);
    CHECK(m.has_wheel && m.wheel_revs == 10000 && m.wheel_evt == 1024 && !m.wheel_evt_2048);
    CHECK(m.has_crank && m.crank_revs == 5 && m.crank_evt == 2048);
    const uint8_t crank_only[] = { 0x02, 0x05, 0x00, 0x00, 0x08 };
    CHECK(sensor_parse_csc(crank_only, sizeof crank_only, &m) == 0 && !m.has_wheel && m.crank_revs == 5);
    CHECK_EQ(sensor_parse_csc(both, 7, &m), -1);
}

static void power(void)
{
    sensor_meas_t m;
    /* flags: balance + wheel + crank; 250 W; balance; wheel 100 revs at 2048/2048 s (kept in 1/2048 s); crank 7 at 1024 */
    const uint8_t d[] = { 0x31, 0x00, 0xFA, 0x00, 0x64, 0x64, 0, 0, 0, 0x00, 0x08, 0x07, 0x00, 0x00, 0x04 };
    CHECK(sensor_parse_power(d, sizeof d, &m) == 0);
    CHECK(m.has_power && m.power_w == 250);
    CHECK(m.has_wheel && m.wheel_revs == 100 && m.wheel_evt == 2048 && m.wheel_evt_2048);
    CHECK(m.has_crank && m.crank_revs == 7 && m.crank_evt == 1024);
    CHECK(sensor_parse_power((uint8_t[]){ 0x00, 0x00, 0xF6, 0xFF }, 4, &m) == 0 && m.power_w == -10 && !m.has_crank);
    CHECK_EQ(sensor_parse_power(d, 12, &m), -1);
}

static void rates(void)
{
    sensor_rate_t r = { .rev16 = true };
    CHECK_NEAR(sensor_rate_feed(&r, 65534, 64512), 0, 0);
    CHECK_NEAR(sensor_rate_feed(&r, 0, 1024), 60, 1e-3);   /* 2 revs in 2048/1024 s, both counters wrap */
    for (int i = 0; i < SENSOR_STALE_REPEATS - 1; i++) CHECK_NEAR(sensor_rate_feed(&r, 0, 1024), 60, 1e-3);
    CHECK_NEAR(sensor_rate_feed(&r, 0, 1024), 0, 0);              /* no new revolution for 3 notifications */
    sensor_rate_t w = { 0 };
    sensor_rate_feed(&w, 0xFFFFFFFFu, 0);
    CHECK_NEAR(sensor_rate_feed(&w, 1, 512), 2 * 120.0, 1e-3);    /* 32-bit wheel counter wraps too */
}

int main(void)
{
    RUN(heart_rate);
    RUN(csc);
    RUN(power);
    RUN(rates);
    return DONE();
}
