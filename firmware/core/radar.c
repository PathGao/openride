#include "radar.h"
#include <math.h>
#include <string.h>

#define FAST_OFF_MPS (RADAR_FAST_MPS - 2.0f)   /* hysteresis: a car hovering at the threshold does not flicker */

void radar_init(radar_t *r) { memset(r, 0, sizeof *r); }

void radar_disconnect(radar_t *r) { radar_init(r); }

int radar_feed_v1(radar_t *r, const uint8_t *d, size_t n, uint32_t now)
{
    if (n < 1 || (n - 1) % 3) return -1;
    radar_target_t next[RADAR_MAX];
    int k = 0;
    for (size_t i = 1; i < n && k < RADAR_MAX; i += 3) {
        if (!(d[i] & 0x80)) continue;
        radar_target_t t = { .id = d[i] & 0x7F, .threat = openride_link_RadarThreat_RADAR_THREAT_APPROACHING,
                             .side = openride_link_Side_SIDE_NONE, .range_m = d[i + 1], .closing_mps = NAN, .seen_ms = now };
        for (int j = 0; j < r->n; j++) {
            const radar_target_t *p = &r->t[j];
            if (p->id != t.id) continue;
            uint32_t dt = now - p->seen_ms;
            if (dt < 50) { t = *p; break; }        /* too close in time for a difference: keep the last estimate */
            float v = (p->range_m - t.range_m) * 1000.0f / (float)dt;
            t.closing_mps = isnan(p->closing_mps) ? v : 0.5f * p->closing_mps + 0.5f * v;
            bool fast = p->threat == openride_link_RadarThreat_RADAR_THREAT_FAST ? t.closing_mps >= FAST_OFF_MPS
                                                                                  : t.closing_mps >= RADAR_FAST_MPS;
            if (fast) t.threat = openride_link_RadarThreat_RADAR_THREAT_FAST;
            break;
        }
        next[k++] = t;
    }
    memcpy(r->t, next, sizeof next[0] * (size_t)k);
    r->n = k;
    r->connected = true;
    r->last_ms = now;
    return 0;
}

void radar_feed_ant(radar_t *r, const antp_radar_page_t *p, uint32_t now)
{
    if (!p->has) return;
    r->n = RADAR_MAX;                     /* ANT+ keeps slots; empty ones have threat 0 */
    for (int i = 0; i < 4; i++) {
        const antp_target_t *s = &p->t[i];
        radar_target_t *t = &r->t[p->first + i];
        /* ANT+ side: 1 right, 2 left; proto Side: 1 left, 2 right */
        *t = (radar_target_t){ .id = (uint8_t)(p->first + i + 1), .threat = s->threat > 2 ? 2 : s->threat,
                               .side = s->side == 1 ? openride_link_Side_SIDE_RIGHT : s->side == 2 ? openride_link_Side_SIDE_LEFT
                                                                                    : openride_link_Side_SIDE_NONE,
                               .range_m = s->range_m, .closing_mps = s->closing_mps, .seen_ms = now };
    }
    r->connected = true;
    r->last_ms = now;
}

void radar_view(radar_t *r, uint32_t now, radar_view_t *v)
{
    memset(v, 0, sizeof *v);
    if (r->connected && now - r->last_ms >= RADAR_LOST_MS) radar_init(r);
    v->connected = r->connected;
    for (int i = 0; i < r->n; i++) {
        radar_target_t t = r->t[i];
        if (!t.threat || now - t.seen_ms >= RADAR_SLOT_MS) continue;
        int j = v->n++;
        while (j > 0 && v->t[j - 1].range_m > t.range_m) { v->t[j] = v->t[j - 1]; j--; }
        v->t[j] = t;
        if (t.threat > v->threat) v->threat = t.threat;
    }
}

void radar_snap(const radar_view_t *v, radar_snap_t *s)
{
    memset(s, 0, sizeof *s);                   /* padding too: the sensors thread compares snapshots bytewise */
    s->connected = v->connected;
    s->threat = v->threat;
    s->n = (uint8_t)v->n;
    for (int i = 0; i < v->n; i++) {
        const radar_target_t *t = &v->t[i];
        float c = t->closing_mps;
        s->car[i] = (radar_car_t){ t->id, t->threat, t->side, (uint16_t)fminf(t->range_m * 10 + 0.5f, 65535),
                                   isnan(c) || c < 0 ? -1 : (int16_t)fminf(c * 100 + 0.5f, 32767) };
    }
}

void radar_to_pb(const radar_snap_t *s, uint64_t utc_ms, openride_link_RadarData *pb)
{
    memset(pb, 0, sizeof *pb);
    pb->utc_ms = utc_ms;
    pb->connected = s->connected;
    pb->threat = (openride_link_RadarThreat)s->threat;
    for (int i = 0; i < s->n; i++) {
        const radar_car_t *c = &s->car[i];
        openride_link_RadarTarget *t = &pb->targets[pb->targets_count++];
        t->track_id = c->id;
        t->range_dm = c->range_dm;
        t->has_closing_cm_s = c->closing_cm_s >= 0;
        if (t->has_closing_cm_s) t->closing_cm_s = (uint32_t)c->closing_cm_s;
        t->threat = (openride_link_RadarThreat)c->threat;
        t->side = (openride_link_Side)c->side;
    }
}
