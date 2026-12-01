#include "fit.h"
#include <string.h>

#define FIT_EPOCH_S 631065600LL   /* 1989-12-31T00:00:00Z in Unix seconds */
#define HDR_SIZE 14
#define PROFILE_VERSION 2132      /* any 2.x profile; we only use long-standing fields */

/* base types */
#define T_ENUM 0x00
#define T_U8   0x02
#define T_U16  0x84
#define T_S32  0x85
#define T_U32  0x86
#define T_STR  0x07
#define T_F32  0x88
#define T_U32Z 0x8C
#define T_BYTE 0x0D

/* global message numbers */
#define M_FILE_ID 0
#define M_SESSION 18
#define M_LAP 19
#define M_RECORD 20
#define M_EVENT 21
#define M_DEVICE_INFO 23
#define M_ACTIVITY 34
#define M_FIELD_DESC 206
#define M_DEV_DATA_ID 207

#define L_RECORD 0   /* local message type kept for records */
#define L_OTHER 1    /* redefined before every other message */

typedef struct { uint8_t num, size, type; } fdef_t;
typedef struct { uint8_t b[160]; size_t n; } buf_t;

static void put8(buf_t *b, uint32_t v) { b->b[b->n++] = (uint8_t)v; }
static void put16(buf_t *b, uint32_t v) { put8(b, v); put8(b, v >> 8); }
static void put32(buf_t *b, uint32_t v) { put16(b, v); put16(b, v >> 16); }
static void putstr(buf_t *b, const char *s, size_t size)
{
    size_t l = strlen(s);
    if (l > size - 1) l = size - 1;
    memcpy(b->b + b->n, s, l);
    memset(b->b + b->n + l, 0, size - l);
    b->n += size;
}

uint16_t fit_crc(uint16_t crc, const void *p, size_t n)
{
    static const uint16_t t[16] = { 0x0000, 0xCC01, 0xD801, 0x1400, 0xF001, 0x3C00, 0x2800, 0xE401,
                                    0xA001, 0x6C00, 0x7800, 0xB401, 0x5000, 0x9C01, 0x8801, 0x4400 };
    const uint8_t *b = p;
    while (n--) {
        uint8_t c = *b++;
        uint16_t x = t[crc & 0xF];
        crc = ((crc >> 4) & 0x0FFF) ^ x ^ t[c & 0xF];
        x = t[crc & 0xF];
        crc = ((crc >> 4) & 0x0FFF) ^ x ^ t[(c >> 4) & 0xF];
    }
    return crc;
}

static uint32_t fit_time(int64_t utc_ms) { return (uint32_t)(utc_ms / 1000 - FIT_EPOCH_S); }

static void out(fit_t *e, const void *p, size_t n)
{
    if (e->err) return;
    if (e->sink.write(e->sink.ctx, p, n)) { e->err = -1; return; }
    e->crc = fit_crc(e->crc, p, n);
    e->data_size += (uint32_t)n;
}

static void define(fit_t *e, uint8_t local, uint16_t global, const fdef_t *f, uint8_t nf, uint8_t n_dev, const uint8_t *dev_sizes)
{
    buf_t b = { .n = 0 };
    put8(&b, 0x40 | (n_dev ? 0x20 : 0) | local);
    put8(&b, 0);          /* reserved */
    put8(&b, 0);          /* little endian */
    put16(&b, global);
    put8(&b, nf);
    for (uint8_t i = 0; i < nf; i++) { put8(&b, f[i].num); put8(&b, f[i].size); put8(&b, f[i].type); }
    out(e, b.b, b.n);
    if (!n_dev) return;
    b.n = 0;
    put8(&b, n_dev);
    for (uint8_t i = 0; i < n_dev; i++) { put8(&b, i); put8(&b, dev_sizes[i]); put8(&b, 0); }
    out(e, b.b, b.n);
}

/* Write a one-off message: definition on L_OTHER, then the data in b (without its header byte). */
static void message(fit_t *e, uint16_t global, const fdef_t *f, uint8_t nf, const buf_t *b)
{
    define(e, L_OTHER, global, f, nf, 0, NULL);
    uint8_t h = L_OTHER;
    out(e, &h, 1);
    out(e, b->b, b->n);
}

static const uint8_t APP_ID[16] = { 'o','p','e','n','r','i','d','e', 0x2c,0x5e,0x91,0x0a,0x47,0xd3,0x6b,0x01 };

static void dev_description(fit_t *e, uint8_t idx, const char *name, const char *units, uint8_t type)
{
    static const fdef_t f[] = { {0,1,T_U8}, {1,1,T_U8}, {2,1,T_U8}, {3,FIT_DEV_NAME_MAX,T_STR}, {8,16,T_STR} };
    buf_t b = { .n = 0 };
    put8(&b, 0);
    put8(&b, idx);
    put8(&b, type);
    putstr(&b, name, FIT_DEV_NAME_MAX);
    putstr(&b, units ? units : "", 16);
    message(e, M_FIELD_DESC, f, 5, &b);
}

static const fdef_t REC_F[] = { {253,4,T_U32}, {0,4,T_S32}, {1,4,T_S32}, {2,2,T_U16}, {3,1,T_U8},
                                {4,1,T_U8}, {5,4,T_U32}, {6,2,T_U16}, {7,2,T_U16} };

static void define_record(fit_t *e)
{
    uint8_t sizes[FIT_MAX_DEV];
    sizes[0] = 1;
    for (uint8_t i = 1; i < e->n_dev; i++) sizes[i] = 4;
    define(e, L_RECORD, M_RECORD, REC_F, sizeof REC_F / sizeof REC_F[0], e->n_dev, sizes);
}

static void event(fit_t *e, uint32_t ts, uint8_t ev, uint8_t type)
{
    static const fdef_t f[] = { {253,4,T_U32}, {0,1,T_ENUM}, {1,1,T_ENUM} };
    buf_t b = { .n = 0 };
    put32(&b, ts);
    put8(&b, ev);
    put8(&b, type);
    message(e, M_EVENT, f, 3, &b);
}

static void stats_reset(fit_stats_t *s, uint32_t ts, const fit_stats_t *prev)
{
    memset(s, 0, sizeof *s);
    s->start_ts = s->last_ts = ts;
    if (prev && prev->has_dist) { s->start_dist_cm = s->last_dist_cm = prev->last_dist_cm; s->has_dist = true; }
}

static void stats_add(fit_stats_t *s, uint32_t ts, uint32_t dist_cm, bool has_dist, uint32_t speed, uint32_t hr, uint32_t pw)
{
    s->last_ts = ts;
    if (has_dist) {
        if (!s->has_dist) s->start_dist_cm = dist_cm;
        s->last_dist_cm = dist_cm;
        s->has_dist = true;
    }
    if (speed != 0xFFFF && speed > s->max_speed) s->max_speed = speed;
    if (hr != 0xFF) { s->hr_sum += hr; s->hr_n++; if (hr > s->max_hr) s->max_hr = hr; }
    if (pw != 0xFFFF) { s->pw_sum += pw; s->pw_n++; if (pw > s->max_pw) s->max_pw = pw; }
}

/* Common to records written live and records found by fit_recover. */
static void account(fit_t *e, uint32_t ts, uint32_t dist_cm, bool has_dist, uint32_t speed, uint32_t hr, uint32_t pw)
{
    stats_add(&e->ses, ts, dist_cm, has_dist, speed, hr, pw);
    stats_add(&e->lap, ts, dist_cm, has_dist, speed, hr, pw);
    if (pw != 0xFFFF && e->running) coach_np_add(&e->np, (uint16_t)pw);
    e->last_ts = ts;
}

/* Fold the open running interval into timer_ms without stopping the timer. */
static void timer_split(fit_t *e, uint32_t ts)
{
    if (!e->running) return;
    uint32_t d = (ts - e->running_since) * 1000u;
    e->ses.timer_ms += d;
    e->lap.timer_ms += d;
    e->running_since = ts;
}

static void timer_edge(fit_t *e, bool running, uint32_t ts)
{
    if (running == e->running) return;
    timer_split(e, ts);
    e->running = running;
    e->running_since = ts;
}

static void sync(fit_t *e, uint32_t ts)
{
    if (e->err || !e->sink.sync) return;
    if (e->sink.sync(e->sink.ctx)) { e->err = -1; return; }
    e->synced_ts = ts;
}

static void head_init(fit_t *e, const fit_file_info_t *info, fit_sink_t sink)
{
    memset(e, 0, sizeof *e);
    e->sink = sink;
    e->info = *info;
    uint32_t ts = fit_time(info->start_utc_ms);
    stats_reset(&e->ses, ts, NULL);
    stats_reset(&e->lap, ts, NULL);
    e->running = true;
    e->running_since = e->last_ts = ts;
    coach_np_init(&e->np);
}

static void header(uint8_t h[HDR_SIZE], uint32_t data_size)
{
    h[0] = HDR_SIZE;
    h[1] = 0x20;                               /* protocol 2.0: developer fields */
    h[2] = PROFILE_VERSION & 0xFF;
    h[3] = PROFILE_VERSION >> 8;
    for (int i = 0; i < 4; i++) h[4 + i] = (uint8_t)(data_size >> (8 * i));
    memcpy(h + 8, ".FIT", 4);
    uint16_t c = fit_crc(0, h, 12);
    h[12] = (uint8_t)c;
    h[13] = (uint8_t)(c >> 8);
}

int fit_begin(fit_t *e, const fit_file_info_t *info, fit_sink_t sink)
{
    head_init(e, info, sink);
    uint8_t h[HDR_SIZE];
    header(h, 0);
    if (sink.write(sink.ctx, h, HDR_SIZE)) return e->err = -1;
    uint32_t ts = e->last_ts;

    static const fdef_t fid[] = { {0,1,T_ENUM}, {1,2,T_U16}, {2,2,T_U16}, {3,4,T_U32Z}, {4,4,T_U32} };
    buf_t b = { .n = 0 };
    put8(&b, 4);                     /* type = activity */
    put16(&b, 255);                  /* manufacturer = development */
    put16(&b, info->product);
    put32(&b, info->serial);
    put32(&b, ts);
    message(e, M_FILE_ID, fid, 5, &b);

    static const fdef_t did[] = { {1,16,T_BYTE}, {3,1,T_U8}, {4,4,T_U32} };
    b.n = 0;
    memcpy(b.b, APP_ID, 16);
    b.n = 16;
    put8(&b, 0);
    put32(&b, info->sw_version_x100);
    message(e, M_DEV_DATA_ID, did, 3, &b);

    strcpy(e->dev_name[0], "position_source");
    e->n_dev = 1;
    dev_description(e, 0, e->dev_name[0], "", T_U8);

    static const fdef_t dinfo[] = { {253,4,T_U32}, {0,1,T_U8}, {2,2,T_U16}, {4,2,T_U16}, {5,2,T_U16} };
    b.n = 0;
    put32(&b, ts);
    put8(&b, 0);                     /* device_index = creator */
    put16(&b, 255);
    put16(&b, info->product);
    put16(&b, info->sw_version_x100);
    message(e, M_DEVICE_INFO, dinfo, 5, &b);

    event(e, ts, 0, 0);              /* timer start */
    define_record(e);
    sync(e, ts);                     /* the file exists on the disk from the first second */
    return e->err;
}

static int dev_index(fit_t *e, const fit_dev_field_t *f)
{
    char name[FIT_DEV_NAME_MAX];
    size_t ls = strlen(f->source_id), lk = strlen(f->key);
    if (ls + 1 + lk >= sizeof name) return -1;
    memcpy(name, f->source_id, ls);
    name[ls] = '/';
    memcpy(name + ls + 1, f->key, lk + 1);
    for (int i = 1; i < e->n_dev; i++)
        if (!strcmp(e->dev_name[i], name)) return i;
    if (e->n_dev == FIT_MAX_DEV) return -1;    /* full: field not recorded */
    int i = e->n_dev++;
    strcpy(e->dev_name[i], name);
    dev_description(e, (uint8_t)i, name, f->units, T_F32);
    define_record(e);
    return i;
}

int fit_record(fit_t *e, const snap_pos_t *p, const snap_sensor_t *s, const fit_dev_field_t *extra, size_t n_extra)
{
    int idx[FIT_MAX_DEV];
    for (size_t i = 0; i < n_extra && i < FIT_MAX_DEV; i++) idx[i] = dev_index(e, &extra[i]);

    uint32_t ts = fit_time(p->utc_ms);
    bool fix = p->state != FUS_NO_FIX;
    uint32_t speed = 0xFFFF;
    if (fix) {
        float mm = p->speed_mps * 1000.0f + 0.5f;
        speed = mm > 65534.0f ? 0xFFFE : (uint32_t)mm;
    }
    uint32_t hr = s && (s->present & SNAP_HAS_HR) ? (s->hr_bpm > 254 ? 254 : s->hr_bpm) : 0xFF;
    uint32_t cad = s && (s->present & SNAP_HAS_CADENCE) ? (s->cadence_rpm > 254 ? 254 : s->cadence_rpm) : 0xFF;
    uint32_t pw = s && (s->present & SNAP_HAS_POWER) ? (s->power_w > 0xFFFE ? 0xFFFE : s->power_w) : 0xFFFF;
    uint32_t dist_cm = p->dist_m * 100u;

    buf_t b = { .n = 0 };
    put8(&b, L_RECORD);
    put32(&b, ts);
    put32(&b, fix ? (uint32_t)(int32_t)(p->lat * (2147483648.0 / 180.0)) : 0x7FFFFFFF);
    put32(&b, fix ? (uint32_t)(int32_t)(p->lon * (2147483648.0 / 180.0)) : 0x7FFFFFFF);
    float alt = (p->alt_m + 500.0f) * 5.0f + 0.5f;   /* outside -500..12606 m the field has no encoding */
    put16(&b, fix && p->alt_valid && alt >= 0.0f && alt < 65535.0f ? (uint32_t)alt : 0xFFFF);
    put8(&b, hr);
    put8(&b, cad);
    put32(&b, dist_cm);
    put16(&b, speed);
    put16(&b, pw);
    put8(&b, (uint32_t)p->state);
    for (int d = 1; d < e->n_dev; d++) {
        float v;
        uint32_t raw = 0xFFFFFFFFu;                /* float32 invalid */
        for (size_t i = 0; i < n_extra && i < FIT_MAX_DEV; i++)
            if (idx[i] == d) { v = extra[i].value; memcpy(&raw, &v, 4); }
        put32(&b, raw);
    }
    out(e, b.b, b.n);
    account(e, ts, dist_cm, true, speed, hr, pw);
    if (ts - e->synced_ts >= FIT_SYNC_S) sync(e, ts);
    return e->err;
}

int fit_timer(fit_t *e, bool running, int64_t utc_ms)
{
    uint32_t ts = fit_time(utc_ms);
    if (running == e->running) return e->err;
    timer_edge(e, running, ts);
    event(e, ts, 0, running ? 0 : 4);   /* timer start / stop_all */
    if (!running) sync(e, ts);          /* a pause may be the last thing before the battery dies */
    return e->err;
}

static void put_summary(buf_t *b, const fit_stats_t *s)
{
    uint32_t elapsed = (s->last_ts - s->start_ts) * 1000u;
    uint32_t dist = s->last_dist_cm - s->start_dist_cm;
    uint32_t avg = s->timer_ms ? (uint32_t)((uint64_t)dist * 10000u / s->timer_ms) : 0;   /* cm and ms -> mm/s */
    put32(b, s->start_ts);
    put32(b, elapsed);
    put32(b, s->timer_ms);
    put32(b, dist);
    put16(b, avg > 0xFFFE ? 0xFFFE : avg);
    put16(b, s->max_speed ? s->max_speed : 0xFFFF);
    put8(b, s->hr_n ? (uint32_t)(s->hr_sum / s->hr_n) : 0xFF);
    put8(b, s->hr_n ? s->max_hr : 0xFF);
    put16(b, s->pw_n ? (uint32_t)(s->pw_sum / s->pw_n) : 0xFFFF);
    put16(b, s->pw_n ? s->max_pw : 0xFFFF);
}

static void write_lap(fit_t *e, uint8_t trigger)
{
    static const fdef_t f[] = { {253,4,T_U32}, {254,2,T_U16}, {0,1,T_ENUM}, {1,1,T_ENUM}, {24,1,T_ENUM},
                                {2,4,T_U32}, {7,4,T_U32}, {8,4,T_U32}, {9,4,T_U32}, {13,2,T_U16}, {14,2,T_U16},
                                {15,1,T_U8}, {16,1,T_U8}, {19,2,T_U16}, {20,2,T_U16} };
    timer_split(e, e->last_ts);
    buf_t b = { .n = 0 };
    put32(&b, e->last_ts);
    put16(&b, e->laps);
    put8(&b, 9);          /* event = lap */
    put8(&b, 1);          /* event_type = stop */
    put8(&b, trigger);
    put_summary(&b, &e->lap);
    message(e, M_LAP, f, sizeof f / sizeof f[0], &b);
    e->laps++;
    stats_reset(&e->lap, e->last_ts, &e->lap);
}

int fit_lap(fit_t *e)
{
    write_lap(e, 0);      /* manual */
    sync(e, e->last_ts);
    return e->err;
}

/* CRC of header + data, from the data-only CRC: with a zero start value the FIT CRC is linear,
 * so crc(H || D) = crc(H || zeros(|D|)) ^ crc(D). Saves reading the file back. */
static uint16_t file_crc(const uint8_t h[HDR_SIZE], uint16_t data_crc, uint32_t data_size)
{
    uint16_t c = fit_crc(0, h, HDR_SIZE);
    static const uint8_t z[64];
    for (uint32_t left = data_size; left; ) {
        uint32_t k = left > sizeof z ? sizeof z : left;
        c = fit_crc(c, z, k);
        left -= k;
    }
    return c ^ data_crc;
}

int fit_end(fit_t *e)
{
    uint32_t ts = e->last_ts;
    if (e->running) {
        timer_edge(e, false, ts);
        event(e, ts, 0, 4);
    }
    if (e->laps == 0 || e->lap.last_ts > e->lap.start_ts || e->lap.timer_ms) write_lap(e, 7);   /* session_end */

    static const fdef_t sf[] = { {253,4,T_U32}, {254,2,T_U16}, {0,1,T_ENUM}, {1,1,T_ENUM}, {5,1,T_ENUM}, {6,1,T_ENUM},
                                 {28,1,T_ENUM}, {2,4,T_U32}, {7,4,T_U32}, {8,4,T_U32}, {9,4,T_U32}, {14,2,T_U16},
                                 {15,2,T_U16}, {16,1,T_U8}, {17,1,T_U8}, {20,2,T_U16}, {21,2,T_U16}, {25,2,T_U16},
                                 {26,2,T_U16}, {34,2,T_U16}, {35,2,T_U16}, {36,2,T_U16}, {45,2,T_U16} };
    double np = coach_np_get(&e->np);
    uint16_t ftp = e->info.ftp_w;
    buf_t b = { .n = 0 };
    put32(&b, ts);
    put16(&b, 0);
    put8(&b, 8);          /* event = session */
    put8(&b, 1);          /* stop */
    put8(&b, 2);          /* sport = cycling */
    put8(&b, 0);          /* sub_sport = generic */
    put8(&b, 0);          /* trigger = activity_end */
    put_summary(&b, &e->ses);
    put16(&b, 0);         /* first_lap_index */
    put16(&b, e->laps);
    put16(&b, np > 0 ? (uint32_t)(np + 0.5) : 0xFFFF);
    put16(&b, np > 0 && ftp ? (uint32_t)(coach_tss(np, ftp, e->np.n) * 10 + 0.5) : 0xFFFF);
    put16(&b, np > 0 && ftp ? (uint32_t)(coach_if(np, ftp) * 1000 + 0.5) : 0xFFFF);
    put16(&b, ftp ? ftp : 0xFFFF);
    message(e, M_SESSION, sf, sizeof sf / sizeof sf[0], &b);

    static const fdef_t af[] = { {253,4,T_U32}, {0,4,T_U32}, {1,2,T_U16}, {2,1,T_ENUM}, {3,1,T_ENUM}, {4,1,T_ENUM}, {5,4,T_U32} };
    b.n = 0;
    put32(&b, ts);
    put32(&b, e->ses.timer_ms);
    put16(&b, 1);
    put8(&b, 0);          /* manual */
    put8(&b, 26);         /* event = activity */
    put8(&b, 1);          /* stop */
    put32(&b, ts + (uint32_t)e->info.tz_offset_s);
    message(e, M_ACTIVITY, af, sizeof af / sizeof af[0], &b);
    if (e->err) return e->err;

    uint8_t h[HDR_SIZE];
    header(h, e->data_size);
    uint16_t c = file_crc(h, e->crc, e->data_size);
    uint8_t cb[2] = { (uint8_t)c, (uint8_t)(c >> 8) };
    if (e->sink.write(e->sink.ctx, cb, 2) || e->sink.patch(e->sink.ctx, 0, h, HDR_SIZE)) return e->err = -1;
    sync(e, ts);
    return e->err;
}

/* ---------------- recovery ---------------- */

typedef struct {
    uint16_t global;
    uint8_t  nf, n_dev;
    fdef_t   f[64];
    uint16_t dev_bytes;
    uint16_t size;
    bool     used;
} rdef_t;

static uint32_t rd_le(const uint8_t *p, uint8_t n)
{
    uint32_t v = 0;
    for (uint8_t i = 0; i < n && i < 4; i++) v |= (uint32_t)p[i] << (8 * i);
    return v;
}

static uint32_t field(const rdef_t *d, const uint8_t *data, uint8_t num, uint32_t invalid)
{
    uint16_t off = 0;
    for (uint8_t i = 0; i < d->nf; i++) {
        if (d->f[i].num == num && d->f[i].size <= 4) return rd_le(data + off, d->f[i].size);
        off += d->f[i].size;
    }
    return invalid;
}

int fit_recover(fit_source_t src, fit_sink_t sink, uint16_t ftp_w)
{
    static fit_t e;            /* large; recovery runs once at boot */
    static rdef_t defs[16];
    uint8_t h[HDR_SIZE], buf[512];
    if (src.read(src.ctx, 0, h, HDR_SIZE) != HDR_SIZE || h[0] != HDR_SIZE || memcmp(h + 8, ".FIT", 4)) return -2;
    memset(defs, 0, sizeof defs);

    /* Pass 1: find the end of the last complete message and rebuild the statistics. */
    fit_file_info_t info = { .ftp_w = ftp_w };
    bool started = false;
    uint32_t off = HDR_SIZE, good = HDR_SIZE;
    uint16_t laps = 0;
    for (;;) {
        uint8_t rh;
        if (src.read(src.ctx, off, &rh, 1) != 1 || (rh & 0x80)) break;   /* EOF or compressed header (never written) */
        rdef_t *d = &defs[rh & 0x0F];
        if (rh & 0x40) {
            uint8_t fx[5];
            if (src.read(src.ctx, off + 1, fx, 5) != 5 || fx[1] != 0) break;
            rdef_t nd = { .global = (uint16_t)rd_le(fx + 2, 2), .nf = fx[4], .used = true };
            if (nd.nf > 64 || src.read(src.ctx, off + 6, buf, nd.nf * 3u) != nd.nf * 3u) break;
            uint32_t len = 6 + nd.nf * 3u;
            for (uint8_t i = 0; i < nd.nf; i++) {
                nd.f[i] = (fdef_t){ buf[i * 3], buf[i * 3 + 1], buf[i * 3 + 2] };
                nd.size += buf[i * 3 + 1];
            }
            if (rh & 0x20) {
                uint8_t nd_n;
                if (src.read(src.ctx, off + len, &nd_n, 1) != 1 || nd_n > FIT_MAX_DEV || src.read(src.ctx, off + len + 1, buf, nd_n * 3u) != nd_n * 3u) break;
                for (uint8_t i = 0; i < nd_n; i++) nd.dev_bytes += buf[i * 3 + 1];
                nd.n_dev = nd_n;
                len += 1 + nd_n * 3u;
            }
            *d = nd;
            off += len;
            good = off;
            continue;
        }
        if (!d->used) break;
        uint32_t len = 1u + d->size + d->dev_bytes;
        if (d->size > sizeof buf || src.read(src.ctx, off + 1, buf, d->size) != d->size) break;
        if (src.read(src.ctx, off + len - 1, &rh, 1) != 1) break;      /* message must be complete */
        uint32_t ts = field(d, buf, 253, 0xFFFFFFFF);
        if (d->global == M_FILE_ID && !started) {
            info.start_utc_ms = ((int64_t)field(d, buf, 4, 0) + FIT_EPOCH_S) * 1000;
            info.product = (uint16_t)field(d, buf, 2, 0);
            info.serial = field(d, buf, 3, 0);
            head_init(&e, &info, sink);
            started = true;
        } else if (!started) {
            break;
        } else if (d->global == M_DEVICE_INFO) {
            e.info.sw_version_x100 = (uint16_t)field(d, buf, 5, 0);
        } else if (d->global == M_RECORD && ts != 0xFFFFFFFF) {
            uint32_t dist = field(d, buf, 5, 0xFFFFFFFF);
            account(&e, ts, dist, dist != 0xFFFFFFFF, field(d, buf, 6, 0xFFFF), field(d, buf, 3, 0xFF), field(d, buf, 7, 0xFFFF));
        } else if (d->global == M_EVENT && field(d, buf, 0, 0xFF) == 0 && ts != 0xFFFFFFFF) {
            timer_edge(&e, field(d, buf, 1, 0xFF) == 0, ts);
            e.last_ts = ts > e.last_ts ? ts : e.last_ts;
        } else if (d->global == M_LAP) {
            timer_split(&e, e.last_ts);
            stats_reset(&e.lap, e.last_ts, &e.lap);
            laps++;
        } else if (d->global == M_SESSION || d->global == M_ACTIVITY) {
            break;              /* the file was being finished; redo the summary from here */
        }
        off += len;
        good = off;
    }
    if (!started) return -2;
    e.laps = laps;
    e.info.ftp_w = ftp_w;

    /* Pass 2: copy the good bytes (header first, patched later) and finish. */
    if (sink.write(sink.ctx, h, HDR_SIZE)) return -1;
    for (uint32_t p = HDR_SIZE; p < good; ) {
        size_t k = good - p > sizeof buf ? sizeof buf : good - p;
        if (src.read(src.ctx, p, buf, k) != k) return -1;
        out(&e, buf, k);
        p += (uint32_t)k;
    }
    return fit_end(&e);
}
