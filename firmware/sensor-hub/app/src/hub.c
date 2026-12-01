#include "hub.h"
#include <string.h>
#include "antp.h"
#include "hub_frame.h"
#include "sensor.h"

#ifndef HUB_FW_VERSION
#define HUB_FW_VERSION "0.1.0"
#endif
#ifndef HUB_SOC
#define HUB_SOC "host"
#endif

#define ANT_WANTED_TIMEOUT 12       /* x 2.5 s = 30 s high-priority search, then retry */
#define ANT_SCAN_TIMEOUT 12

typedef openride_link_SensorType stype_t;
#define ST(x) openride_link_SensorType_SENSOR_##x

uint8_t hub_ant_type(stype_t t)
{
    switch (t) {
    case ST(HEART_RATE): return ANTP_HR;
    case ST(POWER): return ANTP_POWER;
    case ST(SPEED_CADENCE): return ANTP_SPEED_CADENCE;
    case ST(SPEED): return ANTP_SPEED;
    case ST(CADENCE): return ANTP_CADENCE;
    case ST(RADAR): return ANTP_RADAR;
    default: return 0;
    }
}

stype_t hub_sensor_type(uint8_t a)
{
    switch (a) {
    case ANTP_HR: return ST(HEART_RATE);
    case ANTP_POWER: return ST(POWER);
    case ANTP_SPEED_CADENCE: return ST(SPEED_CADENCE);
    case ANTP_SPEED: return ST(SPEED);
    case ANTP_CADENCE: return ST(CADENCE);
    case ANTP_RADAR: return ST(RADAR);
    default: return openride_link_SensorType_SENSOR_TYPE_UNSPECIFIED;
    }
}

static bool is_ant(const openride_hub_SensorId *id) { return id->transport == openride_link_SensorTransport_SENSOR_TRANSPORT_ANT; }

static bool id_eq(const openride_hub_SensorId *a, const openride_hub_SensorId *b)
{
    if (a->transport != b->transport) return false;
    if (is_ant(a))
        return a->ant_device_number == b->ant_device_number && a->ant_device_type == b->ant_device_type &&
               a->ant_transmission_type == b->ant_transmission_type;
    return a->address.size == 6 && b->address.size == 6 && !memcmp(a->address.bytes, b->address.bytes, 6);
}

static openride_hub_SensorId ant_id(hub_ant_id_t a)
{
    openride_hub_SensorId id = openride_hub_SensorId_init_zero;
    id.transport = openride_link_SensorTransport_SENSOR_TRANSPORT_ANT;
    id.ant_device_number = a.num;
    id.ant_device_type = a.type;
    id.ant_transmission_type = a.trans;
    return id;
}

static openride_hub_SensorId ble_id(const uint8_t addr[6], bool random)
{
    openride_hub_SensorId id = openride_hub_SensorId_init_zero;
    id.transport = openride_link_SensorTransport_SENSOR_TRANSPORT_BLE;
    id.address.size = 6;
    memcpy(id.address.bytes, addr, 6);
    id.ble_random = random;
    return id;
}

static void send(hub_t *h, openride_hub_HubMsg *m) { h->io.send(h->io.ctx, m); }

static void result(hub_t *h, uint32_t req, openride_hub_ResultCode code)
{
    if (!req) return;
    openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
    m.req = req;
    m.which_body = openride_hub_HubMsg_result_tag;
    m.body.result.code = code;
    send(h, &m);
}

static void info(hub_t *h, uint32_t req, uint32_t now)
{
    openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
    m.req = req;
    m.which_body = openride_hub_HubMsg_info_tag;
    openride_hub_HubInfo *i = &m.body.info;
    i->proto_version = HUB_PROTO_VERSION;
    i->min_proto_version = HUB_MIN_PROTO_VERSION;
    strncpy(i->fw_version, HUB_FW_VERSION, sizeof i->fw_version - 1);
    strncpy(i->soc, HUB_SOC, sizeof i->soc - 1);
    i->ant_available = h->ant_ok;
    i->ant_key_set = h->key_set;
    i->max_sensors = HUB_MAX_SENSORS;
    i->reset_reason = h->reset_reason;
    i->uptime_ms = now;
    send(h, &m);
}

static openride_hub_LinkStatus status_of(const hub_t *h, const hub_sensor_t *s)
{
    if (!h->active) return openride_hub_LinkStatus_LINK_IDLE;
    return s->st == HUB_LINK_CONNECTED ? openride_hub_LinkStatus_LINK_CONNECTED : openride_hub_LinkStatus_LINK_SEARCHING;
}

/* Push LinkState when what the main controller sees changes. */
static void report(hub_t *h, hub_sensor_t *s)
{
    openride_hub_LinkStatus st = status_of(h, s);
    if (st == s->reported) return;
    s->reported = st;
    openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
    m.which_body = openride_hub_HubMsg_link_tag;
    m.body.link.has_id = true;
    m.body.link.id = s->id;
    m.body.link.status = st;
    send(h, &m);
}

/* ---- ANT channels ---- */

static int ch_alloc(hub_t *h)
{
    for (int c = 0; c < HUB_ANT_CHANNELS; c++)
        if (h->ch[c].use == CH_FREE) return c;
    return -1;
}

static void ch_close(hub_t *h, int c)
{
    h->ch[c].use = CH_CLOSING;
    h->io.ant_close(h->io.ctx, (uint8_t)c);
}

static void ant_wanted_open(hub_t *h, int i, uint32_t now)
{
    hub_sensor_t *s = &h->s[i];
    int c = ch_alloc(h);
    hub_ant_cfg_t cfg = { .id = { (uint16_t)s->id.ant_device_number, (uint8_t)s->id.ant_device_type,
                                  (uint8_t)s->id.ant_transmission_type },
                          .period = antp_period((uint8_t)s->id.ant_device_type), .search_timeout = ANT_WANTED_TIMEOUT };
    if (c < 0 || !cfg.period || !h->io.ant_open(h->io.ctx, (uint8_t)c, &cfg)) {
        s->st = HUB_LINK_WAIT;                  /* no channel free (one still closing) or refused: try later */
        s->retry_at = now + HUB_ANT_RETRY_MS;
        return;
    }
    h->ch[c] = (hub_ch_t){ CH_WANTED, (uint8_t)i };
    s->ch = c;
    s->st = HUB_LINK_SEARCHING;
}

static void scan_ant_open(hub_t *h, stype_t t)
{
    int c = ch_alloc(h);
    if (c < 0 || !h->io.ant_open(h->io.ctx, (uint8_t)c, &h->scan_cfg[t])) return;   /* retried on the next tick */
    h->ch[c] = (hub_ch_t){ CH_SCAN, (uint8_t)t };
}

static bool scan_ant_running(const hub_t *h, stype_t t)
{
    for (int c = 0; c < HUB_ANT_CHANNELS; c++)
        if (h->ch[c].use == CH_SCAN && h->ch[c].owner == t) return true;
    return false;
}

/* ---- sensors ---- */

static void sensor_stop(hub_t *h, hub_sensor_t *s)
{
    if (s->ch >= 0) { ch_close(h, s->ch); s->ch = -1; }
    if (!is_ant(&s->id) && (s->st == HUB_LINK_CONNECTED || s->st == HUB_LINK_CONNECTING)) {
        if (h->connecting == s - h->s) h->connecting = -1;
        h->io.ble_disconnect(h->io.ctx, s->id.address.bytes);
    }
    s->st = HUB_LINK_NONE;
    radar_disconnect(&s->radar);
    s->radar_any = false;
}

static void sensor_start(hub_t *h, int i, uint32_t now)
{
    hub_sensor_t *s = &h->s[i];
    if (is_ant(&s->id)) ant_wanted_open(h, i, now);
    else { s->st = HUB_LINK_WAIT; s->retry_at = now; }
}

static int find_sensor(hub_t *h, const openride_hub_SensorId *id)
{
    for (int i = 0; i < HUB_MAX_SENSORS; i++)
        if (h->s[i].used && id_eq(&h->s[i].id, id)) return i;
    return -1;
}

static int find_ble(hub_t *h, const uint8_t addr[6])
{
    for (int i = 0; i < HUB_MAX_SENSORS; i++)
        if (h->s[i].used && !is_ant(&h->s[i].id) && !memcmp(h->s[i].id.address.bytes, addr, 6)) return i;
    return -1;
}

static openride_hub_ResultCode set_sensors(hub_t *h, const openride_hub_SetSensors *l, uint32_t now)
{
    for (pb_size_t k = 0; k < l->sensors_count; k++) {
        const openride_hub_WantedSensor *w = &l->sensors[k];
        if (!w->has_id) return openride_hub_ResultCode_RESULT_BAD_REQUEST;
        if (is_ant(&w->id)) {
            if (!antp_period((uint8_t)w->id.ant_device_type) || w->id.ant_device_number > 0xFFFF)
                return openride_hub_ResultCode_RESULT_BAD_REQUEST;
            if (!h->ant_ok) return openride_hub_ResultCode_RESULT_RADIO_ERROR;
            if (!h->key_set) return openride_hub_ResultCode_RESULT_NO_ANT_KEY;
        } else if (w->id.address.size != 6) {
            return openride_hub_ResultCode_RESULT_BAD_REQUEST;
        }
    }
    /* Drop what left the list, keep what stayed (its link is not touched), add the rest. */
    for (int i = 0; i < HUB_MAX_SENSORS; i++) {
        if (!h->s[i].used) continue;
        bool keep = false;
        for (pb_size_t k = 0; k < l->sensors_count && !keep; k++) keep = id_eq(&h->s[i].id, &l->sensors[k].id);
        if (!keep) { sensor_stop(h, &h->s[i]); h->s[i].used = false; }
    }
    for (pb_size_t k = 0; k < l->sensors_count; k++) {
        const openride_hub_WantedSensor *w = &l->sensors[k];
        if (find_sensor(h, &w->id) >= 0) continue;
        int i = 0;
        while (h->s[i].used) i++;                    /* sensors_count <= HUB_MAX_SENSORS (nanopb max_count) */
        hub_sensor_t *s = &h->s[i];
        *s = (hub_sensor_t){ .used = true, .id = w->id, .type = w->type, .ch = -1 };
        if (is_ant(&w->id)) s->type = hub_sensor_type((uint8_t)w->id.ant_device_type);
        radar_init(&s->radar);
        if (h->active) sensor_start(h, i, now);
        report(h, s);
    }
    return openride_hub_ResultCode_RESULT_OK;
}

/* ---- scan ---- */

static bool want_type(const hub_t *h, stype_t t) { return t < 8 && (h->scan_types >> t & 1); }

static void scan_stop(hub_t *h)
{
    if (!h->scanning) return;
    h->scanning = false;
    for (int c = 0; c < HUB_ANT_CHANNELS; c++)
        if (h->ch[c].use == CH_SCAN) ch_close(h, c);
    if (h->scan_ble) h->io.ble_scan(h->io.ctx, false);
    openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
    m.which_body = openride_hub_HubMsg_scan_tag;
    m.body.scan.scanning = false;
    send(h, &m);
}

static openride_hub_ResultCode scan_start(hub_t *h, const openride_hub_ScanStart *a, uint32_t now)
{
    if (!h->active) return openride_hub_ResultCode_RESULT_BAD_REQUEST;
    if (a->ant && !h->ant_ok) return openride_hub_ResultCode_RESULT_RADIO_ERROR;
    if (a->ant && !h->key_set) return openride_hub_ResultCode_RESULT_NO_ANT_KEY;
    scan_stop(h);
    h->scan_types = 0;
    for (pb_size_t k = 0; k < a->types_count; k++)
        if (a->types[k] > 0 && a->types[k] < 8) h->scan_types |= (uint8_t)(1u << a->types[k]);
    if (!a->types_count) h->scan_types = 0xFE;
    h->n_found = 0;
    h->scanning = true;
    h->scan_until = a->timeout_s ? now + a->timeout_s * 1000u : 0;
    h->scan_ble = a->ble && h->io.ble_scan(h->io.ctx, true);
    for (stype_t t = 1; t < 8; t++) {
        h->scan_want_ant[t] = a->ant && want_type(h, t) && hub_ant_type(t);
        if (!h->scan_want_ant[t]) continue;
        uint8_t at = hub_ant_type(t);
        h->scan_cfg[t] = (hub_ant_cfg_t){ .id = { 0, at, 0 }, .period = antp_period(at), .search_timeout = ANT_SCAN_TIMEOUT };
        scan_ant_open(h, t);
    }
    openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
    m.which_body = openride_hub_HubMsg_scan_tag;
    m.body.scan.scanning = true;
    send(h, &m);
    return (a->ble && !h->scan_ble) ? openride_hub_ResultCode_RESULT_RADIO_ERROR : openride_hub_ResultCode_RESULT_OK;
}

/* Report a device once per scan. */
static void found(hub_t *h, const openride_hub_SensorId *id, stype_t t, int8_t rssi, const char *name)
{
    for (int i = 0; i < h->n_found; i++)
        if (id_eq(&h->found[i], id)) return;
    if (h->n_found < HUB_FOUND_MAX) h->found[h->n_found++] = *id;
    openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
    m.which_body = openride_hub_HubMsg_found_tag;
    m.body.found.has_id = true;
    m.body.found.id = *id;
    m.body.found.type = t;
    m.body.found.rssi = rssi;
    if (name) strncpy(m.body.found.name, name, sizeof m.body.found.name - 1);
    send(h, &m);
}

/* ---- power ---- */

static void go_idle(hub_t *h)
{
    scan_stop(h);
    h->active = false;
    for (int i = 0; i < HUB_MAX_SENSORS; i++)
        if (h->s[i].used) { sensor_stop(h, &h->s[i]); report(h, &h->s[i]); }
}

static void go_active(hub_t *h, uint32_t now)
{
    if (h->active) return;
    h->active = true;
    for (int i = 0; i < HUB_MAX_SENSORS; i++)
        if (h->s[i].used) { sensor_start(h, i, now); report(h, &h->s[i]); }
}

/* ---- entry points ---- */

void hub_init(hub_t *h, const hub_io_t *io, bool ant_ok, openride_hub_ResetReason why)
{
    memset(h, 0, sizeof *h);
    h->io = *io;
    h->ant_ok = ant_ok;
    h->active = true;
    h->reset_reason = why;
    h->connecting = -1;
}

void hub_start(hub_t *h, uint32_t now) { info(h, 0, now); }

void hub_main(hub_t *h, const openride_hub_MainMsg *m, uint32_t now)
{
    openride_hub_ResultCode r = openride_hub_ResultCode_RESULT_OK;
    switch (m->which_body) {
    case openride_hub_MainMsg_get_info_tag:
        info(h, m->req, now);
        return;
    case openride_hub_MainMsg_set_ant_key_tag:
        if (!h->ant_ok || !h->io.ant_key(h->io.ctx, m->body.set_ant_key.key)) r = openride_hub_ResultCode_RESULT_RADIO_ERROR;
        else h->key_set = true;
        break;
    case openride_hub_MainMsg_scan_start_tag:
        r = scan_start(h, &m->body.scan_start, now);
        break;
    case openride_hub_MainMsg_scan_stop_tag:
        scan_stop(h);
        break;
    case openride_hub_MainMsg_set_sensors_tag:
        r = set_sensors(h, &m->body.set_sensors, now);
        break;
    case openride_hub_MainMsg_power_tag:
        switch (m->body.power.mode) {
        case openride_hub_PowerMode_POWER_ACTIVE: go_active(h, now); break;
        case openride_hub_PowerMode_POWER_IDLE: go_idle(h); break;
        case openride_hub_PowerMode_POWER_OFF:
            go_idle(h);
            result(h, m->req, r);
            h->io.power_off(h->io.ctx);
            return;
        default: r = openride_hub_ResultCode_RESULT_BAD_REQUEST; break;
        }
        break;
    default:                                         /* light (not implemented in v1) and bodies from newer mains */
        r = openride_hub_ResultCode_RESULT_UNSUPPORTED;
        break;
    }
    result(h, m->req, r);
}

static void radar_push(hub_t *h, hub_sensor_t *s, uint32_t now, bool force)
{
    radar_view_t v;
    radar_snap_t snap;
    memset(&snap, 0, sizeof snap);                /* compared with memcmp below */
    radar_view(&s->radar, now, &v);
    radar_snap(&v, &snap);
    if (s->radar_any && !memcmp(&snap, &s->radar_sent, sizeof snap)) return;
    if (!force && s->radar_any && snap.connected && now - s->radar_ms < HUB_RADAR_MIN_MS) return;
    if (!s->radar_any && !snap.connected) return;
    s->radar_sent = snap;
    s->radar_any = true;
    s->radar_ms = now;
    openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
    m.which_body = openride_hub_HubMsg_radar_tag;
    openride_hub_Radar *r = &m.body.radar;
    r->has_id = true;
    r->id = s->id;
    r->t_ms = now;
    r->connected = snap.connected;
    r->threat = (openride_link_RadarThreat)snap.threat;
    r->cars_count = snap.n;
    for (int i = 0; i < snap.n; i++) {
        const radar_car_t *c = &snap.car[i];
        openride_hub_RadarCar *o = &r->cars[i];
        o->track_id = c->id;
        o->threat = (openride_link_RadarThreat)c->threat;
        o->side = (openride_link_Side)c->side;
        o->range_dm = c->range_dm;
        o->has_closing_cm_s = c->closing_cm_s >= 0;
        if (o->has_closing_cm_s) o->closing_cm_s = (uint32_t)c->closing_cm_s;
    }
    send(h, &m);
}

void hub_tick(hub_t *h, uint32_t now)
{
    if (h->scanning) {
        if (h->scan_until && (int32_t)(now - h->scan_until) >= 0) scan_stop(h);
        else
            for (stype_t t = 1; t < 8; t++)
                if (h->scan_want_ant[t] && !scan_ant_running(h, t)) scan_ant_open(h, t);
    }
    if (!h->active) return;
    for (int i = 0; i < HUB_MAX_SENSORS; i++) {
        hub_sensor_t *s = &h->s[i];
        if (!s->used) continue;
        if (s->type == ST(RADAR) && s->radar_any) radar_push(h, s, now, false);
        if (s->st != HUB_LINK_WAIT || (int32_t)(now - s->retry_at) < 0) continue;
        if (is_ant(&s->id)) ant_wanted_open(h, i, now);
        else if (h->connecting < 0) {
            if (h->io.ble_connect(h->io.ctx, s->id.address.bytes, s->id.ble_random, s->type)) {
                s->st = HUB_LINK_CONNECTING;
                h->connecting = i;
            } else {
                s->retry_at = now + HUB_BLE_RETRY_MS;
            }
        }
        report(h, s);
    }
}

static void reading(hub_t *h, const openride_hub_SensorId *id, const antp_reading_t *r, uint32_t now)
{
    openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
    m.which_body = openride_hub_HubMsg_reading_tag;
    openride_hub_Reading *o = &m.body.reading;
    o->has_id = true;
    o->id = *id;
    o->t_ms = now;
    o->has_hr_bpm = r->has_hr;
    o->hr_bpm = r->hr_bpm;
    o->has_power_w = r->has_power || r->m.has_power;
    o->power_w = r->has_power ? r->power_w : r->m.power_w > 0 ? (uint32_t)r->m.power_w : 0;
    o->has_cadence_rpm = r->has_cadence_rpm;
    o->cadence_rpm = r->cadence_rpm;
    o->has_wheel_revs = r->m.has_wheel;
    o->wheel_revs = r->m.wheel_revs;
    o->wheel_evt = r->m.wheel_evt;
    o->wheel_evt_2048 = r->m.wheel_evt_2048;
    o->has_crank_revs = r->m.has_crank;
    o->crank_revs = r->m.crank_revs;
    o->crank_evt = r->m.crank_evt;
    send(h, &m);
}

void hub_ant_rx(hub_t *h, uint8_t ch, const uint8_t page[8], hub_ant_id_t id, int8_t rssi, uint32_t now)
{
    if (ch >= HUB_ANT_CHANNELS) { h->dropped++; return; }
    hub_ch_t *c = &h->ch[ch];
    if (c->use == CH_SCAN) {
        if (!id.num) return;                      /* no extended data: cannot identify it */
        openride_hub_SensorId sid = ant_id(id);
        found(h, &sid, (stype_t)c->owner, rssi, NULL);
        hub_ant_cfg_t *cfg = &h->scan_cfg[c->owner];
        if (cfg->n_exclude == HUB_ANT_EXCLUDE) {    /* forget the oldest; it is in found[] and not reported again */
            memmove(cfg->exclude, cfg->exclude + 1, sizeof cfg->exclude[0] * (HUB_ANT_EXCLUDE - 1));
            cfg->n_exclude--;
        }
        cfg->exclude[cfg->n_exclude++] = id;
        ch_close(h, ch);                           /* reopened by the tick with the device excluded */
        return;
    }
    if (c->use != CH_WANTED) { h->dropped++; return; }
    hub_sensor_t *s = &h->s[c->owner];
    s->st = HUB_LINK_CONNECTED;
    report(h, s);
    uint8_t type = (uint8_t)s->id.ant_device_type;
    if (type == ANTP_RADAR) {
        antp_radar_page_t p;
        if (antp_decode_radar(page, &p)) { radar_feed_ant(&s->radar, &p, now); radar_push(h, s, now, false); }
        return;
    }
    antp_reading_t r;
    if (antp_decode(type, page, &r)) reading(h, &s->id, &r, now);
}

void hub_ant_search(hub_t *h, uint8_t ch, uint32_t now)
{
    if (ch >= HUB_ANT_CHANNELS || h->ch[ch].use != CH_WANTED) return;
    hub_sensor_t *s = &h->s[h->ch[ch].owner];
    s->st = HUB_LINK_SEARCHING;
    report(h, s);
}

void hub_ant_closed(hub_t *h, uint8_t ch, uint32_t now)
{
    if (ch >= HUB_ANT_CHANNELS) return;
    hub_ch_t *c = &h->ch[ch];
    if (c->use == CH_WANTED) {                    /* search timed out: try again later */
        hub_sensor_t *s = &h->s[c->owner];
        s->ch = -1;
        s->st = HUB_LINK_WAIT;
        s->retry_at = now + HUB_ANT_RETRY_MS;
        report(h, s);
    }
    *c = (hub_ch_t){ CH_FREE, 0 };                /* scan channels are reopened by the tick while scanning */
}

void hub_ble_adv(hub_t *h, const uint8_t addr[6], bool random, int8_t rssi, stype_t t, const char *name, uint32_t now)
{
    if (!h->scanning || !h->scan_ble || !want_type(h, t)) return;
    openride_hub_SensorId id = ble_id(addr, random);
    found(h, &id, t, rssi, name);
}

void hub_ble_up(hub_t *h, const uint8_t addr[6], bool ok, uint32_t now)
{
    int i = find_ble(h, addr);
    if (i < 0 || h->s[i].st != HUB_LINK_CONNECTING) {
        h->dropped++;
        if (ok) h->io.ble_disconnect(h->io.ctx, addr);   /* removed or idled while connecting */
        return;
    }
    if (h->connecting == i) h->connecting = -1;
    hub_sensor_t *s = &h->s[i];
    s->st = ok ? HUB_LINK_CONNECTED : HUB_LINK_WAIT;
    s->retry_at = now + HUB_BLE_RETRY_MS;
    report(h, s);
}

void hub_ble_down(hub_t *h, const uint8_t addr[6], uint32_t now)
{
    int i = find_ble(h, addr);
    if (i < 0 || (h->s[i].st != HUB_LINK_CONNECTED && h->s[i].st != HUB_LINK_CONNECTING)) return;
    if (h->connecting == i) h->connecting = -1;
    hub_sensor_t *s = &h->s[i];
    s->st = HUB_LINK_WAIT;
    s->retry_at = now + HUB_BLE_RETRY_MS;
    if (s->type == ST(RADAR)) { radar_disconnect(&s->radar); radar_push(h, s, now, true); }
    report(h, s);
}

void hub_ble_data(hub_t *h, const uint8_t addr[6], const uint8_t *d, uint16_t n, uint32_t now)
{
    int i = find_ble(h, addr);
    if (i < 0 || h->s[i].st != HUB_LINK_CONNECTED) { h->dropped++; return; }
    hub_sensor_t *s = &h->s[i];
    antp_reading_t r;
    memset(&r, 0, sizeof r);
    switch (s->type) {
    case ST(HEART_RATE): {
        uint16_t bpm;
        if (sensor_parse_hr(d, n, &bpm)) return;
        r.has_hr = true;
        r.hr_bpm = bpm;
        break;
    }
    case ST(SPEED_CADENCE): case ST(SPEED): case ST(CADENCE):
        if (sensor_parse_csc(d, n, &r.m)) return;
        break;
    case ST(POWER):
        if (sensor_parse_power(d, n, &r.m)) return;
        break;
    case ST(RADAR):
        if (!radar_feed_v1(&s->radar, d, n, now)) radar_push(h, s, now, false);
        return;
    default:
        return;
    }
    reading(h, &s->id, &r, now);
}
