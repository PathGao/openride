#include "nmea.h"
#include <stdlib.h>
#include <string.h>

#define NO_TOD   (-1)
#define TOD_NONE (-2)          /* sentence without a time field (receiver has no time yet) */
#define MAX_FIELDS 24

void nmea_init(nmea_t *p)
{
    memset(p, 0, sizeof *p);
    p->rmc_tod = p->gga_tod = NO_TOD;
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static bool num(const char *s, double *out)
{
    if (!*s) return false;
    char *end;
    *out = strtod(s, &end);
    return *end == 0;
}

static int32_t tod_ms(const char *s)        /* hhmmss[.sss] */
{
    double v;
    if (!num(s, &v) || strlen(s) < 6) return TOD_NONE;
    int hh = (int)(v / 10000), mm = (int)(v / 100) % 100;
    double ss = v - hh * 10000 - mm * 100;
    return (int32_t)(hh * 3600000 + mm * 60000 + (int32_t)(ss * 1000 + 0.5));
}

static bool coord(const char *v, const char *hemi, double *out)   /* (d)ddmm.mmmm */
{
    double x;
    if (!num(v, &x) || !*hemi) return false;
    int deg = (int)(x / 100);
    *out = deg + (x - deg * 100) / 60;
    if (*hemi == 'S' || *hemi == 'W') *out = -*out;
    return true;
}

static int64_t days_from_civil(int y, int m, int d)   /* days since 1970-01-01 */
{
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    int yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int64_t)era * 146097 + doe - 719468;
}

/* Start a new epoch when a timed sentence does not belong to the one being assembled. */
static void join_epoch(nmea_t *p, int32_t tod)
{
    int32_t cur = p->rmc_tod != NO_TOD ? p->rmc_tod : p->gga_tod;
    if (cur != NO_TOD && cur != tod) {
        memset(&p->fix, 0, sizeof p->fix);
        p->rmc_tod = p->gga_tod = NO_TOD;
    }
}

static void emit(nmea_t *p, void (*on_fix)(void *, const nmea_fix_t *), void *ctx)
{
    if (p->rmc_tod == NO_TOD || p->gga_tod == NO_TOD) return;
    if (p->cn0_n) {
        p->cn0_last = p->cn0_sum / p->cn0_n;
        p->cn0_sum = 0;
        p->cn0_n = 0;
    }
    p->fix.cn0_avg = p->cn0_last;
    if (on_fix) on_fix(ctx, &p->fix);
    memset(&p->fix, 0, sizeof p->fix);
    p->rmc_tod = p->gga_tod = NO_TOD;
}

static void sentence(nmea_t *p, char *s, void (*on_fix)(void *, const nmea_fix_t *), void *ctx)
{
    char *f[MAX_FIELDS];
    int nf = 0;
    for (char *c = s; nf < MAX_FIELDS; ) {
        f[nf++] = c;
        c = strchr(c, ',');
        if (!c) break;
        *c++ = 0;
    }
    if (strlen(f[0]) != 5) { p->bad++; return; }
    const char *type = f[0] + 2;
    double v;

    if (!strcmp(type, "RMC") && nf >= 10) {
        int32_t tod = tod_ms(f[1]);
        join_epoch(p, tod);
        nmea_fix_t *x = &p->fix;
        bool a = f[2][0] == 'A';
        x->valid = a && (p->gga_tod == NO_TOD || x->valid);
        if (!coord(f[3], f[4], &x->lat) || !coord(f[5], f[6], &x->lon)) x->lat = x->lon = 0;
        x->speed_mps = num(f[7], &v) ? (float)(v * 0.514444) : 0;
        x->course_deg = num(f[8], &v) ? (float)v : 0;
        if (tod >= 0 && strlen(f[9]) == 6) {
            int d = atoi(f[9]);
            int yy = d % 100;   /* two-digit year: 80..99 are 19xx */
            x->utc_ms = days_from_civil(yy < 80 ? 2000 + yy : 1900 + yy, d / 100 % 100, d / 10000) * 86400000LL + tod;
        }
        p->rmc_tod = tod;
        emit(p, on_fix, ctx);
    } else if (!strcmp(type, "GGA") && nf >= 11) {
        int32_t tod = tod_ms(f[1]);
        join_epoch(p, tod);
        nmea_fix_t *x = &p->fix;
        bool q = atoi(f[6]) > 0;
        x->valid = q && (p->rmc_tod == NO_TOD || x->valid);
        x->sats = (uint8_t)atoi(f[7]);
        x->hdop = num(f[8], &v) ? (float)v : 99.9f;
        x->alt_valid = num(f[9], &v);
        x->alt_m = x->alt_valid ? (float)v : 0;
        p->gga_tod = tod;
        emit(p, on_fix, ctx);
    } else if (!strcmp(type, "GSV") && nf >= 4) {
        for (int i = 7; i < nf; i += 4)
            if (num(f[i], &v) && v > 0) {
                p->cn0_sum += (float)v;
                p->cn0_n++;
            }
    }
}

void nmea_feed(nmea_t *p, const uint8_t *buf, size_t n,
               void (*on_fix)(void *ctx, const nmea_fix_t *fix), void *ctx)
{
    for (size_t i = 0; i < n; i++) {
        char c = (char)buf[i];
        if (c == '$') {                       /* a new sentence; a cut-off one before it is dropped */
            if (p->in_line && p->n) p->bad++;
            p->in_line = true;
            p->n = 0;
            continue;
        }
        if (!p->in_line) continue;
        if (c == '\r' || c == '\n') {
            p->in_line = false;
            p->line[p->n] = 0;
            char *star = strrchr(p->line, '*');
            if (!star || strlen(star) != 3 || hexval(star[1]) < 0 || hexval(star[2]) < 0) { p->bad++; continue; }
            uint8_t sum = 0;
            for (char *q = p->line; q < star; q++) sum ^= (uint8_t)*q;
            if (sum != (uint8_t)(hexval(star[1]) << 4 | hexval(star[2]))) { p->bad++; continue; }
            *star = 0;
            sentence(p, p->line, on_fix, ctx);
            continue;
        }
        if (p->n + 1 >= NMEA_LINE_MAX) { p->in_line = false; p->bad++; continue; }
        p->line[p->n++] = c;
    }
}
