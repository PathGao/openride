#include "csv.h"
#include <stdarg.h>
#include <stdio.h>

static const char HEADER[] =
    "time_utc,lat_deg,lon_deg,alt_m,speed_mps,heading_deg,distance_m,"
    "heart_rate_bpm,cadence_rpm,power_w,position_source\r\n";

const char *csv_source_name(fusion_state_t st)
{
    static const char *n[] = { "none", "phone", "gnss", "dead_reckoning", "rejoin", "dead_reckoning_lost" };
    _Static_assert(sizeof n / sizeof *n == FUS_DR_LOST + 1, "one name per fusion_state_t");
    return (unsigned)st < sizeof n / sizeof n[0] ? n[st] : "none";
}

size_t csv_header(char *buf, size_t cap)
{
    int n = snprintf(buf, cap, "%s", HEADER);
    return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}

typedef struct { char *b; size_t cap, n; int bad; } w_t;

static void w(w_t *o, const char *fmt, ...)
{
    if (o->bad) return;
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(o->b + o->n, o->cap - o->n, fmt, ap);
    va_end(ap);
    if (k < 0 || (size_t)k >= o->cap - o->n) { o->bad = 1; return; }
    o->n += (size_t)k;
}

size_t csv_row(char *buf, size_t cap, const snap_pos_t *p, const snap_sensor_t *s)
{
    w_t o = { buf, cap, 0, cap == 0 };
    int64_t sec = p->utc_ms / 1000;
    int64_t days = sec / 86400, rem = sec % 86400;
    /* civil date from days since 1970-01-01 (Howard Hinnant's algorithm), avoids gmtime on the device */
    int64_t z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
    int64_t doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    int d = (int)(doy - (153 * mp + 2) / 5 + 1), m = (int)(mp < 10 ? mp + 3 : mp - 9);
    int y = (int)(yoe + era * 400 + (m <= 2));
    w(&o, "%04d-%02d-%02dT%02d:%02d:%02dZ,", y, m, d, (int)(rem / 3600), (int)(rem / 60 % 60), (int)(rem % 60));

    if (p->state != FUS_NO_FIX) {
        w(&o, "%.7f,%.7f,", p->lat, p->lon);
        if (p->alt_valid) w(&o, "%.1f", p->alt_m);
        w(&o, ",%.2f,", p->speed_mps);
        if (p->heading_valid) w(&o, "%.1f", p->heading_deg);
        w(&o, ",");
    } else {
        w(&o, ",,,,,");
    }
    w(&o, "%u,", (unsigned)p->dist_m);
    if (s && (s->present & SNAP_HAS_HR)) w(&o, "%u", s->hr_bpm);
    w(&o, ",");
    if (s && (s->present & SNAP_HAS_CADENCE)) w(&o, "%u", s->cadence_rpm);
    w(&o, ",");
    if (s && (s->present & SNAP_HAS_POWER)) w(&o, "%u", s->power_w);
    w(&o, ",%s\r\n", csv_source_name(p->state));
    return o.bad ? 0 : o.n;
}
