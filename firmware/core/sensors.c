#include "sensors.h"
#include <string.h>
#include "antp.h"

static const uint8_t bit[SENS_ROLES] = { SNAP_HAS_HR, SNAP_HAS_POWER, SNAP_HAS_SPEED, SNAP_HAS_CADENCE, 0 };

sens_id_t sens_ant_id(uint16_t num, uint8_t type, uint8_t trans)
{
    return (sens_id_t){ SENS_ANT, { (uint8_t)num, (uint8_t)(num >> 8), type, trans } };
}

static bool same(const sens_id_t *a, const sens_id_t *b) { return !memcmp(a, b, sizeof *a); }

void sensors_init(sensors_t *s)
{
    memset(s, 0, sizeof *s);
    s->wheel_m = SENS_WHEEL_M;
}

static void drop(sensors_t *s, sens_role_t r)
{
    s->slot[r] = (sens_slot_t){ 0 };
    s->snap.present &= (uint8_t)~bit[r];
    if (r == SENS_RADAR) {
        radar_disconnect(&s->radar);
        s->radar_hub = false;
        s->radar_snap = (radar_snap_t){ 0 };
    }
}

void sensors_choose(sensors_t *s, sens_role_t r, const sens_id_t *id)
{
    s->chosen[r] = id != NULL;
    if (id) s->choice[r] = *id;
    if (s->slot[r].has && (!id || !same(id, &s->slot[r].id))) drop(s, r);
}

/* Whether `id` may write role r now; takes the role when it may. */
static bool take(sensors_t *s, sens_role_t r, const sens_id_t *id, uint32_t now)
{
    sens_slot_t *sl = &s->slot[r];
    if (s->chosen[r] && !same(id, &s->choice[r])) return false;
    if (sl->has && !same(id, &sl->id)) {
        bool silent = now - sl->last_ms >= SENS_STALE_MS;
        if (!silent && !(id->transport == SENS_ANT && sl->id.transport == SENS_BLE)) return false;
        drop(s, r);
    }
    if (!sl->has) *sl = (sens_slot_t){ .has = true, .id = *id };
    sl->last_ms = now;
    return true;
}

/* Speed source order (FIRMWARE §7.2): a speed sensor, then a power meter's wheel data (1/2048 s), which never
 * displaces a speed sensor and gives way to one at once. */
static void wheel(sensors_t *s, const sens_id_t *id, const sensor_meas_t *m, uint32_t now)
{
    if (!m->has_wheel) return;
    sens_slot_t *sl = &s->slot[SENS_SPEED];
    bool other = sl->has && !same(id, &sl->id);
    if (other && m->wheel_evt_2048 && !sl->pm && now - sl->last_ms < SENS_STALE_MS) return;
    if (other && !m->wheel_evt_2048 && sl->pm && !s->chosen[SENS_SPEED]) drop(s, SENS_SPEED);
    if (!take(s, SENS_SPEED, id, now)) return;
    sl->pm = m->wheel_evt_2048;
    sl->rate.rev16 = id->transport == SENS_ANT;      /* ANT+ wheel counters are 16 bits, BLE CSC 32 */
    /* wheel_evt for fusion is in 1/1024 s: a 1/2048 s counter goes in by its halved steps, so it still wraps at 65536 */
    if (!sl->raw_ok) s->wheel_evt = sl->pm ? m->wheel_evt / 2 : m->wheel_evt;
    else s->wheel_evt += sl->pm ? (uint16_t)(m->wheel_evt - sl->raw_evt) / 2 : (uint16_t)(m->wheel_evt - sl->raw_evt);
    s->snap.wheel_speed_mps = sensor_rate_feed(&sl->rate, m->wheel_revs, s->wheel_evt) * s->wheel_m / 60;
    s->snap.present |= SNAP_HAS_SPEED;
    if (sl->raw_ok) s->wheel_cum += (m->wheel_revs - sl->raw) & (sl->rate.rev16 ? 0xFFFFu : 0xFFFFFFFFu);
    sl->raw = m->wheel_revs;
    sl->raw_evt = m->wheel_evt;
    sl->raw_ok = true;
    s->wheel_new = true;
}

static void crank(sensors_t *s, const sens_id_t *id, const sensor_meas_t *m, uint32_t now)
{
    if (!m->has_crank || !take(s, SENS_CADENCE, id, now)) return;
    sensor_rate_t *rt = &s->slot[SENS_CADENCE].rate;
    rt->rev16 = true;
    s->snap.cadence_rpm = (uint16_t)(sensor_rate_feed(rt, m->crank_revs, m->crank_evt) + 0.5f);
    s->snap.present |= SNAP_HAS_CADENCE;
    s->cad_new = true;
}

int sensors_feed_ble(sensors_t *s, const sens_id_t *id, sens_ble_kind_t k, const uint8_t *d, size_t n, uint32_t now)
{
    sensor_meas_t m;
    uint16_t bpm;
    switch (k) {
    case SENS_BLE_HR:
        if (sensor_parse_hr(d, n, &bpm)) return -1;
        if (bpm && take(s, SENS_HR, id, now)) { s->snap.hr_bpm = bpm; s->snap.present |= SNAP_HAS_HR; }
        return 0;
    case SENS_BLE_CSC:
        if (sensor_parse_csc(d, n, &m)) return -1;
        wheel(s, id, &m, now);
        crank(s, id, &m, now);
        return 0;
    case SENS_BLE_POWER:
        if (sensor_parse_power(d, n, &m)) return -1;
        if (take(s, SENS_POWER, id, now)) { s->snap.power_w = m.power_w > 0 ? (uint16_t)m.power_w : 0; s->snap.present |= SNAP_HAS_POWER; }
        wheel(s, id, &m, now);
        crank(s, id, &m, now);
        return 0;
    case SENS_BLE_RADAR_V1:
        if (!take(s, SENS_RADAR, id, now)) return 0;
        return radar_feed_v1(&s->radar, d, n, now);
    }
    return -1;
}

int sensors_feed_reading(sensors_t *s, const sens_id_t *id, const antp_reading_t *r, uint32_t now)
{
    bool any = (r->has_hr && r->hr_bpm) || r->has_power || r->has_cadence_rpm || r->m.has_wheel || r->m.has_crank;
    if (r->has_hr && r->hr_bpm && take(s, SENS_HR, id, now)) { s->snap.hr_bpm = r->hr_bpm; s->snap.present |= SNAP_HAS_HR; }
    if (r->has_power && take(s, SENS_POWER, id, now)) { s->snap.power_w = r->power_w; s->snap.present |= SNAP_HAS_POWER; }
    if (r->has_cadence_rpm && take(s, SENS_CADENCE, id, now)) {
        s->snap.cadence_rpm = r->cadence_rpm;
        s->snap.present |= SNAP_HAS_CADENCE;
        s->cad_new = true;
    }
    wheel(s, id, &r->m, now);
    crank(s, id, &r->m, now);
    return any ? 0 : -1;
}

void sensors_feed_radar(sensors_t *s, const sens_id_t *id, const radar_snap_t *v, uint32_t now)
{
    if (!v->connected) {
        if (s->slot[SENS_RADAR].has && same(id, &s->slot[SENS_RADAR].id)) drop(s, SENS_RADAR);
        return;
    }
    if (!take(s, SENS_RADAR, id, now)) return;
    s->radar_hub = true;
    s->radar_snap = *v;
}

void sensors_link_down(sensors_t *s, const sens_id_t *id)
{
    for (int r = 0; r < SENS_ROLES; r++)
        if (s->slot[r].has && same(id, &s->slot[r].id)) drop(s, (sens_role_t)r);
}

void sensors_get(sensors_t *s, uint32_t now, snap_sensor_t *snap, radar_snap_t *radar)
{
    /* The hub sends a radar view only when it changes and says connected = false itself after RADAR_LOST_MS, and its
     * link going down ends the source (sensors_link_down), so a quiet hub radar is not stale. */
    for (int r = 0; r < SENS_ROLES; r++)
        if (s->slot[r].has && now - s->slot[r].last_ms >= SENS_STALE_MS && !(r == SENS_RADAR && s->radar_hub)) drop(s, (sens_role_t)r);
    *snap = s->snap;
    if (s->radar_hub) { *radar = s->radar_snap; return; }
    radar_view_t v;
    radar_view(&s->radar, now, &v);
    radar_snap(&v, radar);
}
