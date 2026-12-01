/* RECORDING.md v1: meta anchors, every stream's line format, and time-ordered merging. */
#include <string.h>
#include "check.h"
#include "recording.h"

static void meta(void)
{
    rcd_meta_t m;
    const char *ok = "{\"format\":\"openride-recording\",\"version\":1,\"device\":\"Pixel 8\",\"android\":35,\n"
                     " \"start_utc_ms\": 1764547200000, \"start_elapsed_ns\" : 5000000000, \"sensors\":[]}";
    CHECK_EQ(rcd_parse_meta(ok, &m), 0);
    CHECK_EQ(m.start_utc_ms, 1764547200000LL);
    CHECK_EQ(rcd_utc_ms(&m, 6500000000LL), 1764547201500LL);
    CHECK_EQ(rcd_parse_meta("{\"format\":\"openride-recording\",\"version\":2,\"start_utc_ms\":1,\"start_elapsed_ns\":1}", &m), -1);
    CHECK_EQ(rcd_parse_meta("{\"format\":\"other\",\"version\":1,\"start_utc_ms\":1,\"start_elapsed_ns\":1}", &m), -1);
    CHECK_EQ(rcd_parse_meta("{\"format\":\"openride-recording\",\"version\":1}", &m), -1);
}

static void lines(void)
{
    rcd_event_t e;
    CHECK_EQ(rcd_parse_line(RCD_LOCATION, "t_ns,lat,lon,alt_m,h_acc_m,v_acc_m,speed_mps,bearing_deg,bearing_valid\n", &e), 0);
    CHECK_EQ(rcd_parse_line(RCD_LOCATION, "\r\n", &e), 0);
    CHECK_EQ(rcd_parse_line(RCD_LOCATION, "100,30.25,120.15,12.5,4.0,,7.9,88.0,true\r\n", &e), 1);
    CHECK_EQ(e.t_ns, 100);
    CHECK_NEAR(e.u.loc.lon, 120.15, 1e-12);
    CHECK(isnan(e.u.loc.v_acc_m) && e.u.loc.bearing_valid);
    CHECK_EQ(rcd_parse_line(RCD_LOCATION, "100,,120.15,1,1,1,1,1,false", &e), -1);   /* no latitude */
    CHECK_EQ(rcd_parse_line(RCD_LOCATION, "100,30.2,120.1", &e), -1);

    CHECK_EQ(rcd_parse_line(RCD_IMU, "200,gyro_u,0.01,-0.02,0.5", &e), 1);
    CHECK(e.u.imu.kind == RCD_GYRO_U && e.u.imu.z == 0.5f);
    CHECK_EQ(rcd_parse_line(RCD_IMU, "200,lidar,0,0,0", &e), -1);

    CHECK_EQ(rcd_parse_line(RCD_BARO, "300,1013.25", &e), 1);
    CHECK_NEAR(e.u.baro.hpa, 1013.25, 1e-3);

    CHECK_EQ(rcd_parse_line(RCD_BLE, "400,180d,2a37,1648", &e), 1);
    CHECK(e.u.ble.service == 0x180d && e.u.ble.chr == 0x2a37 && e.u.ble.len == 2 && e.u.ble.data[1] == 0x48);
    CHECK_EQ(rcd_parse_line(RCD_BLE, "400,180d,2a37,164", &e), -1);
    CHECK_EQ(rcd_parse_line(RCD_BLE, "400,0000180d-0000-1000-8000-00805f9b34fb,2a37,16", &e), -1);   /* 128-bit UUID: refused, not truncated */
    CHECK_EQ(rcd_parse_line(RCD_BLE, "400,18g0,2a37,16", &e), -1);
    CHECK_EQ(rcd_parse_line(RCD_BLE, "400,6a4e3200-667b-11e3-949a-0800200c9a66,6a4e3203-667b-11e3-949a-0800200c9a66,01815000", &e), 1);
    CHECK(e.u.ble.garmin && e.u.ble.service == 0x3200 && e.u.ble.chr == 0x3203 && e.u.ble.len == 4);
    CHECK_EQ(rcd_parse_line(RCD_BLE, "400,6a4e3200-667b-11e3-949a-0800200c9a66,2a37,01", &e), -1);   /* mixed families */
    CHECK_EQ(rcd_parse_line(RCD_BLE, "400,180d,2a37,1648", &e), 1);
    CHECK(!e.u.ble.garmin);

    CHECK_EQ(rcd_parse_line(RCD_NMEA, "500\t$GNRMC,083559.00,A,3015.000,N,12009.000,E,15.4,88.0,011225,,,A*6C\n", &e), 1);
    CHECK(!strncmp(e.u.text, "$GNRMC,083559.00", 16));
    CHECK_EQ(rcd_parse_line(RCD_EVENT, "600,进隧道", &e), 1);
    CHECK(!strcmp(e.u.text, "进隧道"));
    CHECK_EQ(rcd_parse_line(RCD_EVENT, "x,start", &e), -1);
}

typedef struct { const char *const *l; int i; } it_t;
static const char *next(void *c) { it_t *it = c; return it->l[it->i] ? it->l[it->i++] : NULL; }

static void merge_in_time_order(void)
{
    static const char *loc[] = { "t_ns,lat,lon,alt_m,h_acc_m,v_acc_m,speed_mps,bearing_deg,bearing_valid",
                                 "1000,30,120,0,1,1,1,0,false", "3000,30,120,0,1,1,1,0,false", NULL };
    static const char *imu[] = { "t_ns,kind,x,y,z", "500,acc,0,0,9.8", "bad line", "2000,gyro,0,0,0.1", "4000,acc,0,0,9.8", NULL };
    static const char *ev[] = { "t_ns,event", "2500,进隧道", NULL };
    it_t a = { loc, 0 }, b = { imu, 0 }, c = { ev, 0 };
    rcd_source_t src[3] = { { .kind = RCD_LOCATION, .next_line = next, .ctx = &a },
                            { .kind = RCD_IMU, .next_line = next, .ctx = &b },
                            { .kind = RCD_EVENT, .next_line = next, .ctx = &c } };
    int64_t want[] = { 500, 1000, 2000, 2500, 3000, 4000 };
    rcd_kind_t kinds[] = { RCD_IMU, RCD_LOCATION, RCD_IMU, RCD_EVENT, RCD_LOCATION, RCD_IMU };
    rcd_event_t e;
    int n = 0;
    while (rcd_next(src, 3, &e)) {
        if (n < 6) { CHECK_EQ(e.t_ns, want[n]); CHECK_EQ(e.kind, kinds[n]); }
        n++;
    }
    CHECK_EQ(n, 6);
    CHECK_EQ(src[1].bad_lines, 1);
}

int main(void)
{
    RUN(meta);
    RUN(lines);
    RUN(merge_in_time_order);
    return DONE();
}
