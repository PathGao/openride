#include <string.h>
#include "check.h"
#include "csv.h"

static void header_fixed(void)
{
    char b[256];
    size_t n = csv_header(b, sizeof b);
    CHECK(n > 0);
    CHECK(!strcmp(b, "time_utc,lat_deg,lon_deg,alt_m,speed_mps,heading_deg,distance_m,"
                     "heart_rate_bpm,cadence_rpm,power_w,position_source\r\n"));
    CHECK_EQ(csv_header(b, 10), 0);
}

static void row_full(void)
{
    snap_pos_t p = { .utc_ms = 1764547200000LL + 3723000, .lat = 30.25, .lon = 120.15, .alt_m = 12.4f, .alt_valid = true,
                     .speed_mps = 8.25f, .heading_deg = 91.5f, .heading_valid = true, .state = FUS_DR, .dist_m = 1234 };
    snap_sensor_t s = { .present = SNAP_HAS_HR | SNAP_HAS_POWER, .hr_bpm = 140, .power_w = 210, .cadence_rpm = 90 };
    char b[256];
    CHECK(csv_row(b, sizeof b, &p, &s) > 0);
    CHECK(!strcmp(b, "2025-12-01T01:02:03Z,30.2500000,120.1500000,12.4,8.25,91.5,1234,140,,210,dead_reckoning\r\n"));
}

static void row_absent_values_are_empty(void)
{
    snap_pos_t p = { .utc_ms = 951782400000LL, .state = FUS_NO_FIX, .dist_m = 0 };   /* 2000-02-29 */
    char b[256];
    CHECK(csv_row(b, sizeof b, &p, NULL) > 0);
    CHECK(!strcmp(b, "2000-02-29T00:00:00Z,,,,,,0,,,,none\r\n"));
    snap_pos_t q = { .utc_ms = 0, .state = FUS_GNSS, .lat = 1, .lon = 2, .speed_mps = 0.5f };
    CHECK(csv_row(b, sizeof b, &q, NULL) > 0);
    CHECK(!strcmp(b, "1970-01-01T00:00:00Z,1.0000000,2.0000000,,0.50,,0,,,,gnss\r\n"));   /* no alt, frozen heading */
    CHECK_EQ(csv_row(b, 20, &q, NULL), 0);
}

int main(void)
{
    RUN(header_fixed);
    RUN(row_full);
    RUN(row_absent_values_are_empty);
    return DONE();
}
