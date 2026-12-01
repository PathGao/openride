#include "tunnel_ride.h"
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265358979323846
#define GEAR_M (2.105 * 50.0 / 17.0) /* metres per crank revolution in 50x17 */
#define P0_HPA 1010.0               /* weather: the barometer reads about 27 m high against GNSS */

static const char *const names[RCD_KINDS] = { "location.csv", "nmea.txt", "imu.csv", "baro.csv", "ble.csv", "events.csv" };

void ride_path_start(ride_path_t *p, geo_pt_t *buf, size_t max, geo_pt_t o, double brg)
{
    *p = (ride_path_t){ buf, 1, max, brg };
    buf[0] = o;
}

static void step(ride_path_t *p, double m)
{
    if (p->n == p->max) return;
    double h = p->brg * PI / 180;
    p->pts[p->n] = geo_offset(p->pts[p->n - 1], m * cos(h), m * sin(h));
    p->n++;
}

void ride_path_straight(ride_path_t *p, double m) { step(p, m); }

void ride_path_arc(ride_path_t *p, double r, double turn)
{
    int k = (int)ceil(fabs(turn) / 5);          /* a point every 5 degrees */
    double d = turn / k, chord = 2 * r * sin(fabs(d) * PI / 360);
    for (int i = 0; i < k; i++) {
        p->brg += d / 2;
        step(p, chord);
        p->brg += d / 2;
    }
}

static void out(ride_out_t *o, rcd_kind_t k, const char *fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (o->fp[k]) { fputs(line, o->fp[k]); return; }
    if (o->len[k] + n + 1 > o->cap[k]) {
        o->cap[k] = (o->cap[k] + n + 1) * 2;
        o->buf[k] = realloc(o->buf[k], o->cap[k]);
    }
    memcpy(o->buf[k] + o->len[k], line, n + 1);
    o->len[k] += n;
}

void ride_out_free(ride_out_t *o)
{
    for (int k = 0; k < RCD_KINDS; k++) free(o->buf[k]);
    memset(o, 0, sizeof *o);
}

static uint32_t rnd_state;
static double rnd(void)                         /* [-1, 1) */
{
    rnd_state ^= rnd_state << 13;
    rnd_state ^= rnd_state >> 17;
    rnd_state ^= rnd_state << 5;
    return rnd_state / 2147483648.0 - 1;
}

static bool in_tunnel(const ride_spec_t *s, double along) { return along >= s->tunnel_from_m && along < s->tunnel_to_m; }

void ride_write(const ride_spec_t *s, ride_out_t *o, ride_truth_t *tr)
{
    rnd_state = 2463534242u;
    const int64_t t0 = RIDE_T0_NS;
    snprintf(o->meta, sizeof o->meta,
             "{\"format\":\"openride-recording\",\"version\":1,\"device\":\"openride-sim-tunnel\",\"android\":0,"
             "\"start_utc_ms\":1796020200000,\"start_elapsed_ns\":%lld,"
             "\"sensors\":[{\"type\":\"acc\"},{\"type\":\"gyro\"},{\"type\":\"baro\"}],\"ble\":[%s%s%s],\"mount\":\"handlebar\"}\n",
             (long long)t0, s->wheel || (s->cadence && !s->power_wheel) ? "{\"addr_hash\":\"sim-csc\",\"service\":\"1816\",\"char\":\"2a5b\"}" : "",
             (s->wheel || (s->cadence && !s->power_wheel)) && s->power_wheel ? "," : "",
             s->power_wheel ? "{\"addr_hash\":\"sim-pwr\",\"service\":\"1818\",\"char\":\"2a63\"}" : "");
    out(o, RCD_LOCATION, "t_ns,lat,lon,alt_m,h_acc_m,v_acc_m,speed_mps,bearing_deg,bearing_valid\n");
    out(o, RCD_IMU, "t_ns,kind,x,y,z\n");
    out(o, RCD_BARO, "t_ns,hpa\n");
    out(o, RCD_BLE, "t_ns,service,char,hex\n");
    out(o, RCD_EVENT, "t_ns,event\n%lld,start\n", (long long)t0);
    memset(tr, 0, sizeof *tr);
    tr->exit_s = -1;
    enum { CRUISE, BRAKE, STOPPED, ACCEL } ph = ACCEL;
    double along = 0, v = 0, prev_brg = NAN, wheel_evt = 0, crank = 0, crank_evt = 0, stopped_until = 0;
    bool stopped_once = false, was_in = false;
    int exit_s = -1;
    const int hz = s->imu_hz > 0 ? s->imu_hz : 10;
    const double CIRC = s->circ_m > 0 ? s->circ_m : 2.105;
    const double dt = 1.0 / hz;
    for (int i = 0; i <= s->end_s * hz && i / hz < RIDE_MAX_S; i++) {
        double t = (double)i / hz;
        int64_t tn = t0 + (int64_t)i * (1000000000LL / hz);
        /* speed profile: up to v at 1 m/s^2, a stop braking at 2 m/s^2 */
        bool pedal = ph != BRAKE && ph != STOPPED;
        if (s->stop_at_m > 0 && !stopped_once && ph == CRUISE && along >= s->stop_at_m - v * v / 4) ph = BRAKE;
        if (ph == BRAKE && (v -= 2 * dt) <= 0) { v = 0; ph = STOPPED; stopped_until = t + s->stop_s; stopped_once = true; }
        if (ph == STOPPED && t >= stopped_until) ph = ACCEL;
        if (ph == ACCEL && (v += dt) >= s->v) { v = s->v; ph = CRUISE; }
        along += v * dt;
        double brg;
        geo_pt_t p = geo_along(&s->path, along, &brg);
        double dh = isnan(prev_brg) ? 0 : brg - prev_brg;
        dh = dh > 180 ? dh - 360 : dh < -180 ? dh + 360 : dh;
        prev_brg = brg;
        double vib = v > 0.3 ? 1.0 : 0.01;
        if (!s->no_imu) {
            out(o, RCD_IMU, "%lld,acc,%.4f,%.4f,%.4f\n", (long long)tn, vib * rnd(), vib * rnd(), 9.81 + vib * rnd());
            out(o, RCD_IMU, "%lld,gyro,%.5f,%.5f,%.5f\n", (long long)tn, 0.002 * rnd(), 0.002 * rnd(),
                -dh * PI / 180 / dt + s->gyro_bias + 0.002 * rnd());
        }
        /* wheel and crank revolutions: the event time is when the last whole one finished */
        double revs = along / CIRC;
        if (v > 0.05) wheel_evt = t - (revs - floor(revs)) * CIRC / v;
        double rpm = pedal && s->cadence ? v / GEAR_M * 60 : 0;
        if (rpm > 0) { crank += rpm / 60 * dt; crank_evt = t - (crank - floor(crank)) / (rpm / 60); }
        if (i % hz) continue;
        int sec = i / hz;
        double alt = 20 + s->grade * along;
        bool in = in_tunnel(s, along);
        tr->pos[sec] = p;
        tr->alt[sec] = (float)alt;
        tr->tunnel[sec] = in;
        tr->n = sec + 1;
        if (was_in && !in && exit_s < 0) { exit_s = sec; tr->exit_s = sec; }
        if (in != was_in) out(o, RCD_EVENT, "%lld,mark\n", (long long)tn);    /* the rider marks entry and exit */
        was_in = in;
        int since_exit = exit_s < 0 ? -1 : sec - exit_s;
        bool fix = !in && (since_exit < 0 || since_exit >= s->reacq_s);
        if (fix) {
            bool mp = since_exit >= s->reacq_s && since_exit < s->reacq_s + s->multipath_s;
            geo_pt_t g = geo_offset(p, mp ? 60 + 90 * fabs(rnd()) : 1.5 * rnd(), mp ? 40 * rnd() : 1.5 * rnd());
            out(o, RCD_LOCATION, "%lld,%.7f,%.7f,%.1f,%.1f,6.0,%.2f,%.1f,%s\n", (long long)tn, g.lat, g.lon, alt, mp ? 6.0 : 3.0, v,
                brg, v > 1.5 ? "true" : "false");
        }
        out(o, RCD_BARO, "%lld,%.3f\n", (long long)tn + 500000000LL, P0_HPA * pow(1 - alt / 44330.0, 5.255) + 0.005 * rnd());
        /* Event times start below zero: go through int64_t, a negative double to unsigned is undefined. */
        unsigned wr = (unsigned)(int64_t)revs, we = (unsigned)(int64_t)(wheel_evt * 1024) & 0xFFFF, cr = (unsigned)(int64_t)crank & 0xFFFF,
                 ce = (unsigned)(int64_t)(crank_evt * 1024) & 0xFFFF;
        int64_t tb = tn + 200000000LL;
        bool csc_crank = s->cadence && !s->power_wheel;
        if (s->wheel || csc_crank) {
            char hex[32];
            int n = snprintf(hex, sizeof hex, "%02x", (s->wheel ? 1 : 0) | (csc_crank ? 2 : 0));
            if (s->wheel) n += snprintf(hex + n, sizeof hex - n, "%02x%02x%02x%02x%02x%02x", wr & 0xFF, (wr >> 8) & 0xFF, (wr >> 16) & 0xFF,
                                        wr >> 24, we & 0xFF, we >> 8);
            if (csc_crank) snprintf(hex + n, sizeof hex - n, "%02x%02x%02x%02x", cr & 0xFF, cr >> 8, ce & 0xFF, ce >> 8);
            out(o, RCD_BLE, "%lld,1816,2a5b,%s\n", (long long)tb, hex);
        }
        if (s->power_wheel) {            /* flags: wheel (1/2048 s) + crank; 200 W */
            unsigned pe = (unsigned)(int64_t)(wheel_evt * 2048) & 0xFFFF;
            out(o, RCD_BLE, "%lld,1818,2a63,3000c800%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x\n", (long long)tb + 100000000LL,
                wr & 0xFF, (wr >> 8) & 0xFF, (wr >> 16) & 0xFF, wr >> 24, pe & 0xFF, pe >> 8,
                cr & 0xFF, cr >> 8, ce & 0xFF, ce >> 8);
        }
    }
    out(o, RCD_EVENT, "%lld,stop\n", (long long)(t0 + (int64_t)s->end_s * 1000000000LL));
}

int ride_write_dir(const ride_spec_t *s, const char *dir, ride_truth_t *tr)
{
    ride_out_t o = { 0 };
    char p[512];
    int bad = 0;
    for (int k = 0; k < RCD_KINDS; k++) {
        snprintf(p, sizeof p, "%s/%s", dir, names[k]);
        if (!(o.fp[k] = fopen(p, "wb"))) bad = -1;
    }
    if (!bad) ride_write(s, &o, tr);
    for (int k = 0; k < RCD_KINDS; k++) if (o.fp[k]) fclose(o.fp[k]);
    snprintf(p, sizeof p, "%s/meta.json", dir);
    FILE *m = fopen(p, "wb");
    if (!m) return -1;
    fputs(o.meta, m);
    fclose(m);
    return bad;
}
