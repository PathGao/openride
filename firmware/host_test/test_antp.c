/* ANT+ page decoders (core/antp.c), which the sensor hub runs on every page it receives.
 * The data pages are built from the layouts in openant devices/power_meter.py, heart_rate.py, bike_speed_cadence.py
 * (MIT) and StephenHidem/AntPlus BikeRadar.cs (MIT); no captured ANT+ traffic was available. */
#include "antp.h"
#include "check.h"

static void pages(void)
{
    antp_reading_t r;
    static const uint8_t power[8] = { 0x10, 9, 0xFF, 91, 0x10, 0x27, 0x2C, 0x01 };     /* 300 W at 91 rpm */
    CHECK(antp_decode(ANTP_POWER, power, &r) && r.has_power && r.power_w == 300 && r.has_cadence_rpm && r.cadence_rpm == 91);
    static const uint8_t power_nocad[8] = { 0x10, 9, 0xFF, 0xFF, 0, 0, 0xC8, 0 };
    CHECK(antp_decode(ANTP_POWER, power_nocad, &r) && r.power_w == 200 && !r.has_cadence_rpm);
    static const uint8_t torque[8] = { 0x12, 0, 0, 0, 0, 0, 0, 0 };
    CHECK(!antp_decode(ANTP_POWER, torque, &r));
    static const uint8_t spcad[8] = { 0x00, 0x04, 0x10, 0x00, 0x00, 0x08, 0x20, 0x01 };
    CHECK(antp_decode(ANTP_SPEED_CADENCE, spcad, &r));
    CHECK(r.m.has_crank && r.m.crank_evt == 0x400 && r.m.crank_revs == 16 && r.m.has_wheel && r.m.wheel_evt == 0x800 && r.m.wheel_revs == 0x120);
    static const uint8_t speed[8] = { 0x84, 0, 0, 0, 0x00, 0x04, 0x05, 0x00 };
    CHECK(antp_decode(ANTP_SPEED, speed, &r) && r.m.has_wheel && !r.m.has_crank && r.m.wheel_revs == 5);
    CHECK(antp_decode(ANTP_CADENCE, speed, &r) && r.m.has_crank && r.m.crank_revs == 5);

    /* radar page 48: slot 0 approaching on the left at 10 x 3.125 m closing 3 x 3.04 m/s, slot 1 fast on the right */
    static const uint8_t radar[8] = { 48, 0x09, 0x06, 0x0A, 0x05, 0x00, 0x53, 0x00 };
    antp_radar_page_t p;
    CHECK(antp_decode_radar(radar, &p) && p.first == 0);
    CHECK(p.t[0].threat == 1 && p.t[0].side == 2);
    CHECK_NEAR(p.t[0].range_m, 31.25, 1e-3);
    CHECK_NEAR(p.t[0].closing_mps, 9.12, 1e-3);
    CHECK(p.t[1].threat == 2 && p.t[1].side == 1);
    CHECK_NEAR(p.t[1].range_m, 62.5, 1e-3);
    CHECK_NEAR(p.t[1].closing_mps, 15.2, 1e-3);
    CHECK(p.t[2].threat == 0 && p.t[3].threat == 0);
    static const uint8_t radar_b[8] = { 49, 0, 0, 0, 0, 0, 0, 0 };
    CHECK(antp_decode_radar(radar_b, &p) && p.first == 4);
    CHECK(!antp_decode_radar(power, &p));
    CHECK_EQ(antp_period(ANTP_RADAR), 4084);
    CHECK_EQ(antp_period(34), 0);
}

int main(void)
{
    RUN(pages);
    return DONE();
}
