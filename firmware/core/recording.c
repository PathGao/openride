#include "recording.h"
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Value text after "key": in a flat JSON object; NULL if absent. Enough for meta.json's scalar keys. */
static const char *json_val(const char *js, const char *key)
{
    size_t kl = strlen(key);
    for (const char *p = js; (p = strchr(p, '"')); p++) {
        if (!strncmp(p + 1, key, kl) && p[kl + 1] == '"') {
            p += kl + 2;
            while (isspace((unsigned char)*p)) p++;
            if (*p != ':') continue;
            p++;
            while (isspace((unsigned char)*p)) p++;
            return p;
        }
    }
    return NULL;
}

int rcd_parse_meta(const char *js, rcd_meta_t *m)
{
    const char *fmt = json_val(js, "format"), *ver = json_val(js, "version");
    const char *u = json_val(js, "start_utc_ms"), *e = json_val(js, "start_elapsed_ns");
    static const char want[] = "\"openride-recording\"";
    if (!fmt || strncmp(fmt, want, sizeof want - 1) || !ver || !u || !e) return -1;
    m->version = atoi(ver);
    if (m->version != RCD_FORMAT_VERSION) return -1;
    char *end;
    m->start_utc_ms = strtoll(u, &end, 10);
    if (end == u) return -1;
    m->start_elapsed_ns = strtoll(e, &end, 10);
    return end == e ? -1 : 0;
}

int64_t rcd_utc_ms(const rcd_meta_t *m, int64_t t_ns)
{
    return m->start_utc_ms + (t_ns - m->start_elapsed_ns) / 1000000;
}

/* Copy the line into buf and cut it at sep. Returns the number of cells, -1 if the line does not fit. */
static int cells(const char *line, char sep, char *buf, size_t cap, char **out, int max)
{
    size_t l = strcspn(line, "\r\n");
    if (l >= cap) return -1;
    memcpy(buf, line, l);
    buf[l] = 0;
    int n = 0;
    char *p = buf;
    while (n < max) {
        out[n++] = p;
        char *s = strchr(p, sep);
        if (!s) break;
        *s = 0;
        p = s + 1;
    }
    return n;
}

static bool num(const char *s, double *v)
{
    if (!*s) { *v = NAN; return true; }
    char *end;
    *v = strtod(s, &end);
    return *end == 0;
}

static bool i64(const char *s, int64_t *v)
{
    char *end;
    *v = strtoll(s, &end, 10);
    return *s && *end == 0;
}

static int hexval(char c) { return isdigit((unsigned char)c) ? c - '0' : isxdigit((unsigned char)c) ? (tolower((unsigned char)c) - 'a' + 10) : -1; }

/* 16-bit UUID as exactly 4 hex digits, or a Garmin radar UUID (*garmin set). Other 128-bit UUIDs are refused
 * rather than truncated. */
static bool uuid16(const char *s, uint16_t *v, bool *garmin)
{
    static const char base[] = "-667b-11e3-949a-0800200c9a66";
    *garmin = strlen(s) == 36 && !strncmp(s, "6a4e", 4) && !strcmp(s + 8, base);
    if (*garmin) s += 4;
    else if (strlen(s) != 4) return false;
    unsigned x = 0;
    for (int i = 0; i < 4; i++) { int h = hexval(s[i]); if (h < 0) return false; x = x << 4 | (unsigned)h; }
    *v = (uint16_t)x;
    return true;
}

int rcd_parse_line(rcd_kind_t kind, const char *line, rcd_event_t *ev)
{
    char buf[512], *c[10];
    if (!strncmp(line, "t_ns", 4) || strspn(line, " \t\r\n") == strlen(line)) return 0;
    memset(ev, 0, sizeof *ev);
    ev->kind = kind;
    char sep = kind == RCD_NMEA ? '\t' : ',';
    int n = cells(line, sep, buf, sizeof buf, c, kind == RCD_NMEA || kind == RCD_EVENT ? 2 : 10);
    if (n < 2 || !i64(c[0], &ev->t_ns)) return -1;
    double v[8];
    switch (kind) {
    case RCD_LOCATION:
        if (n != 9) return -1;
        for (int i = 0; i < 7; i++) if (!num(c[i + 1], &v[i])) return -1;
        ev->u.loc.lat = v[0];
        ev->u.loc.lon = v[1];
        ev->u.loc.alt_m = (float)v[2];
        ev->u.loc.h_acc_m = (float)v[3];
        ev->u.loc.v_acc_m = (float)v[4];
        ev->u.loc.speed_mps = (float)v[5];
        ev->u.loc.bearing_deg = (float)v[6];
        ev->u.loc.bearing_valid = !strcmp(c[8], "true") || !strcmp(c[8], "1");
        return isnan(v[0]) || isnan(v[1]) ? -1 : 1;
    case RCD_IMU: {
        static const char *k[] = { "acc", "gyro", "mag", "acc_u", "gyro_u", "mag_u" };
        if (n != 5) return -1;
        int i = 0;
        while (i < 6 && strcmp(c[1], k[i])) i++;
        if (i == 6 || !num(c[2], &v[0]) || !num(c[3], &v[1]) || !num(c[4], &v[2])) return -1;
        ev->u.imu.kind = (rcd_imu_kind_t)i;
        ev->u.imu.x = (float)v[0];
        ev->u.imu.y = (float)v[1];
        ev->u.imu.z = (float)v[2];
        return 1;
    }
    case RCD_BARO:
        if (n != 2 || !num(c[1], &v[0]) || isnan(v[0])) return -1;
        ev->u.baro.hpa = (float)v[0];
        return 1;
    case RCD_BLE: {
        bool gs, gc;
        if (n != 4 || !uuid16(c[1], &ev->u.ble.service, &gs) || !uuid16(c[2], &ev->u.ble.chr, &gc) || gs != gc) return -1;
        ev->u.ble.garmin = gs;
        size_t hl = strlen(c[3]);
        if (hl % 2 || hl / 2 > sizeof ev->u.ble.data) return -1;
        for (size_t i = 0; i < hl / 2; i++) {
            int hi = hexval(c[3][2 * i]), lo = hexval(c[3][2 * i + 1]);
            if (hi < 0 || lo < 0) return -1;
            ev->u.ble.data[i] = (uint8_t)(hi << 4 | lo);
        }
        ev->u.ble.len = (uint8_t)(hl / 2);
        return 1;
    }
    case RCD_NMEA: case RCD_EVENT:
        if (strlen(c[1]) >= RCD_TEXT_MAX) return -1;
        strcpy(ev->u.text, c[1]);
        return 1;
    default:
        return -1;
    }
}

static void fill(rcd_source_t *s)
{
    while (!s->has && !s->done) {
        const char *line = s->next_line(s->ctx);
        if (!line) { s->done = true; break; }
        int r = rcd_parse_line(s->kind, line, &s->pending);
        if (r == 1) s->has = true;
        else if (r < 0) s->bad_lines++;
    }
}

int rcd_next(rcd_source_t *src, size_t n, rcd_event_t *ev)
{
    rcd_source_t *best = NULL;
    for (size_t i = 0; i < n; i++) {
        fill(&src[i]);
        if (src[i].has && (!best || src[i].pending.t_ns < best->pending.t_ns)) best = &src[i];
    }
    if (!best) return 0;
    *ev = best->pending;
    best->has = false;
    return 1;
}
