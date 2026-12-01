/* NMEA 0183 parser, FIRMWARE §7.1. Pure: bytes in, one nmea_fix_t per epoch out.
 * An epoch is emitted when RMC and GGA with the same UTC time have both arrived (either order).
 * C/N0 comes from the GSV sentences seen since the previous epoch. GSA is not needed: GGA carries
 * HDOP and the number of satellites used. */
#ifndef OPENRIDE_NMEA_H
#define OPENRIDE_NMEA_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t mono_ms;      /* local monotonic time of the epoch; the parser leaves 0, the caller stamps it */
    int64_t  utc_ms;       /* 0 when the receiver has no date and time yet */
    bool     valid;        /* RMC status A and GGA quality > 0 */
    double   lat, lon;     /* WGS-84 */
    float    alt_m;
    bool     alt_valid;
    float    speed_mps, course_deg;
    float    hdop;
    uint8_t  sats;         /* used in the fix (GGA) */
    float    cn0_avg;      /* dB-Hz over the tracked satellites that report one (GSV); 0 = none */
} nmea_fix_t;

#define NMEA_LINE_MAX 100

typedef struct {
    char line[NMEA_LINE_MAX];
    size_t n;
    bool in_line;
    nmea_fix_t fix;          /* epoch being assembled */
    int32_t rmc_tod, gga_tod;  /* ms of day of the RMC/GGA in `fix`, -1 = not seen */
    float cn0_sum;
    uint16_t cn0_n;
    float cn0_last;          /* average of the previous GSV round */
    uint32_t bad;            /* checksum errors, overlong and malformed lines */
} nmea_t;

void nmea_init(nmea_t *p);
/* Bytes may split sentences anywhere. on_fix runs synchronously for every finished epoch. */
void nmea_feed(nmea_t *p, const uint8_t *buf, size_t n,
               void (*on_fix)(void *ctx, const nmea_fix_t *fix), void *ctx);

#endif
