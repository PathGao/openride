/* FIRMWARE §16 nmea: checksums, half sentences, buffer boundaries, epoch pairing, C/N0. */
#include <stdio.h>
#include <string.h>
#include "check.h"
#include "nmea.h"

static nmea_fix_t got[8];
static int n_got;
static void on_fix(void *ctx, const nmea_fix_t *f) { if (n_got < 8) got[n_got] = *f; n_got++; }

static nmea_t p;
static void reset(void) { nmea_init(&p); n_got = 0; }
static void feed(const char *s) { nmea_feed(&p, (const uint8_t *)s, strlen(s), on_fix, NULL); }

static void sentence(const char *body)          /* adds $, checksum and CRLF */
{
    char buf[128];
    unsigned sum = 0;
    for (const char *c = body; *c; c++) sum ^= (unsigned char)*c;
    snprintf(buf, sizeof buf, "$%s*%02X\r\n", body, sum);
    feed(buf);
}

static const char *GGA = "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47\r\n";
static const char *RMC = "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A\r\n";

static void check_munich(const nmea_fix_t *f)
{
    CHECK(f->valid);
    CHECK_NEAR(f->lat, 48 + 7.038 / 60, 1e-9);
    CHECK_NEAR(f->lon, 11 + 31.0 / 60, 1e-9);
    CHECK_NEAR(f->speed_mps, 22.4 * 0.514444, 1e-3);
    CHECK_NEAR(f->course_deg, 84.4, 1e-3);
    CHECK_EQ(f->utc_ms, 764426119000LL);      /* 1994-03-23 12:35:19 UTC */
    CHECK(f->alt_valid);
    CHECK_NEAR(f->alt_m, 545.4, 1e-3);
    CHECK_NEAR(f->hdop, 0.9, 1e-6);
    CHECK_EQ(f->sats, 8);
    CHECK_EQ(f->mono_ms, 0);
}

static void pair_either_order(void)
{
    reset();
    feed(RMC);
    CHECK_EQ(n_got, 0);
    feed(GGA);
    CHECK_EQ(n_got, 1);
    check_munich(&got[0]);
    reset();
    feed(GGA);
    feed(RMC);
    CHECK_EQ(n_got, 1);
    check_munich(&got[0]);
}

static void byte_by_byte(void)
{
    reset();
    char all[256];
    snprintf(all, sizeof all, "garbage%s%s", GGA, RMC);
    for (size_t i = 0; all[i]; i++) nmea_feed(&p, (const uint8_t *)&all[i], 1, on_fix, NULL);
    CHECK_EQ(n_got, 1);
    check_munich(&got[0]);
    CHECK_EQ(p.bad, 0);
}

static void bad_checksum_and_half_sentence(void)
{
    reset();
    feed("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*48\r\n");   /* checksum off by one */
    feed(RMC);
    CHECK_EQ(n_got, 0);
    CHECK_EQ(p.bad, 1);
    feed("$GPGGA,123519,4807.0");          /* cut off by the next '$' */
    feed(GGA);
    CHECK_EQ(n_got, 1);
    CHECK_EQ(p.bad, 2);
    feed("$GPGGA,no checksum\r\n");
    CHECK_EQ(p.bad, 3);
    char longline[200];
    memset(longline, 'A', sizeof longline);
    longline[0] = '$';
    longline[199] = 0;
    feed(longline);
    feed("\r\n");
    CHECK_EQ(p.bad, 4);
    CHECK_EQ(n_got, 1);
}

static void times_must_match(void)
{
    reset();
    sentence("GNRMC,010203.00,A,3000.000,N,12000.000,E,0.0,0.0,011226,,,A");
    sentence("GNGGA,010204.00,3000.000,N,12000.000,E,1,10,1.0,10.0,M,0,M,,");
    CHECK_EQ(n_got, 0);                     /* RMC of the old epoch is dropped, GGA waits for its RMC */
    sentence("GNRMC,010204.00,A,3000.000,N,12000.000,E,0.0,0.0,011226,,,A");
    CHECK_EQ(n_got, 1);
    CHECK_EQ(got[0].utc_ms % 86400000, 3724000);
}

static void no_fix_is_still_an_epoch(void)
{
    reset();
    sentence("GNRMC,,V,,,,,,,,,,N");
    sentence("GNGGA,,,,,,0,00,99.99,,,,,,");
    CHECK_EQ(n_got, 1);                     /* fusion needs invalid epochs to drive events B and C */
    CHECK(!got[0].valid);
    CHECK(!got[0].alt_valid);
    CHECK_EQ(got[0].utc_ms, 0);
    reset();
    sentence("GNRMC,010203.00,A,3000.000,N,12000.000,E,0.0,0.0,011226,,,A");
    sentence("GNGGA,010203.00,3000.000,N,12000.000,E,0,10,1.0,10.0,M,0,M,,");
    CHECK_EQ(n_got, 1);
    CHECK(!got[0].valid);                   /* RMC says A but GGA quality 0 */
}

static void cn0_from_gsv(void)
{
    reset();
    sentence("GPGSV,2,1,05,01,40,083,40,02,17,308,30,03,07,344,,04,22,228,20,1");
    sentence("GBGSV,1,1,01,05,30,100,50,1");
    sentence("GNRMC,010203.00,A,3000.000,N,12000.000,E,0.0,0.0,011226,,,A");
    sentence("GNGGA,010203.00,3000.000,N,12000.000,E,1,10,1.0,10.0,M,0,M,,");
    CHECK_EQ(n_got, 1);
    CHECK_NEAR(got[0].cn0_avg, (40 + 30 + 20 + 50) / 4.0, 1e-4);   /* the empty one is not tracked */
    sentence("GNRMC,010204.00,A,3000.000,N,12000.000,E,0.0,0.0,011226,,,A");
    sentence("GNGGA,010204.00,3000.000,N,12000.000,E,1,10,1.0,10.0,M,0,M,,");
    CHECK_EQ(n_got, 2);
    CHECK_NEAR(got[1].cn0_avg, 35, 1e-4);   /* no GSV this epoch: the last round stays */
}

int main(void)
{
    RUN(pair_either_order);
    RUN(byte_by_byte);
    RUN(bad_checksum_and_half_sentence);
    RUN(times_must_match);
    RUN(no_fix_is_still_an_epoch);
    RUN(cn0_from_gsv);
    return DONE();
}
