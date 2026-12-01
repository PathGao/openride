#include "hub_client.h"
#include <string.h>

void hub_client_init(hub_client_t *c) { memset(c, 0, sizeof *c); hub_rx_init(&c->rx); }

openride_hub_SensorId hub_client_to_pb(const hub_sensor_ref_t *s)
{
    openride_hub_SensorId id = openride_hub_SensorId_init_zero;
    if (s->id.transport == SENS_ANT) {
        id.transport = openride_link_SensorTransport_SENSOR_TRANSPORT_ANT;
        id.ant_device_number = (uint32_t)(s->id.a[0] | s->id.a[1] << 8);
        id.ant_device_type = s->id.a[2];
        id.ant_transmission_type = s->id.a[3];
    } else {
        id.transport = openride_link_SensorTransport_SENSOR_TRANSPORT_BLE;
        id.address.size = 6;
        memcpy(id.address.bytes, s->id.a, 6);
        id.ble_random = s->ble_random;
    }
    return id;
}

hub_sensor_ref_t hub_client_from_pb(const openride_hub_SensorId *id, openride_link_SensorType type)
{
    hub_sensor_ref_t s = { .type = type };
    if (id->transport == openride_link_SensorTransport_SENSOR_TRANSPORT_ANT) {
        s.id = sens_ant_id((uint16_t)id->ant_device_number, (uint8_t)id->ant_device_type, (uint8_t)id->ant_transmission_type);
    } else {
        s.id.transport = SENS_BLE;
        memcpy(s.id.a, id->address.bytes, id->address.size < 6 ? id->address.size : 6);
        s.ble_random = id->ble_random;
    }
    return s;
}

static void reading(const openride_hub_Reading *i, antp_reading_t *r)
{
    memset(r, 0, sizeof *r);
    r->has_hr = i->has_hr_bpm;
    r->hr_bpm = (uint16_t)i->hr_bpm;
    r->has_power = i->has_power_w;
    r->power_w = (uint16_t)i->power_w;
    r->has_cadence_rpm = i->has_cadence_rpm;
    r->cadence_rpm = (uint8_t)i->cadence_rpm;
    r->m.has_wheel = i->has_wheel_revs;
    r->m.wheel_revs = i->wheel_revs;
    r->m.wheel_evt = (uint16_t)i->wheel_evt;
    r->m.wheel_evt_2048 = i->wheel_evt_2048;
    r->m.has_crank = i->has_crank_revs;
    r->m.crank_revs = (uint16_t)i->crank_revs;
    r->m.crank_evt = (uint16_t)i->crank_evt;
}

static void radar(const openride_hub_Radar *i, radar_snap_t *s)
{
    memset(s, 0, sizeof *s);
    s->connected = i->connected;
    s->threat = (uint8_t)i->threat;
    s->n = (uint8_t)(i->cars_count < RADAR_MAX ? i->cars_count : RADAR_MAX);
    for (int k = 0; k < s->n; k++) {
        const openride_hub_RadarCar *c = &i->cars[k];
        s->car[k] = (radar_car_t){ (uint8_t)c->track_id, (uint8_t)c->threat, (uint8_t)c->side,
                                   (uint16_t)c->range_dm, c->has_closing_cm_s ? (int16_t)c->closing_cm_s : -1 };
    }
}

static bool convert(hub_client_t *c, const openride_hub_HubMsg *m, hub_ev_t *e)
{
    memset(e, 0, sizeof *e);
    e->req = m->req;
    switch (m->which_body) {
    case openride_hub_HubMsg_info_tag: {
        const openride_hub_HubInfo *i = &m->body.info;
        e->kind = HUB_EV_INFO;
        e->u.info.boot = m->req == 0;
        e->u.info.proto_version = i->proto_version;
        e->u.info.min_proto_version = i->min_proto_version;
        /* PROTOCOL §9: each side states the oldest peer it works with; within that range the newer side adapts */
        e->u.info.compatible = i->min_proto_version <= HUB_PROTO_VERSION && i->proto_version >= HUB_MIN_PROTO_VERSION;
        e->u.info.ant_available = i->ant_available;
        e->u.info.ant_key_set = i->ant_key_set;
        e->u.info.max_sensors = i->max_sensors;
        e->u.info.reset_reason = i->reset_reason;
        memcpy(e->u.info.fw_version, i->fw_version, sizeof e->u.info.fw_version);
        memcpy(e->u.info.soc, i->soc, sizeof e->u.info.soc);
        return true;
    }
    case openride_hub_HubMsg_result_tag:
        e->kind = HUB_EV_RESULT;
        e->u.result = m->body.result.code;
        return true;
    case openride_hub_HubMsg_found_tag:
        e->kind = HUB_EV_FOUND;
        e->sensor = hub_client_from_pb(&m->body.found.id, m->body.found.type);
        e->u.found.rssi = m->body.found.rssi;
        memcpy(e->u.found.name, m->body.found.name, sizeof e->u.found.name);
        return true;
    case openride_hub_HubMsg_scan_tag:
        e->kind = HUB_EV_SCAN;
        e->u.scanning = m->body.scan.scanning;
        return true;
    case openride_hub_HubMsg_link_tag:
        e->kind = HUB_EV_LINK;
        e->sensor = hub_client_from_pb(&m->body.link.id, openride_link_SensorType_SENSOR_TYPE_UNSPECIFIED);
        e->u.link = m->body.link.status;
        return true;
    case openride_hub_HubMsg_reading_tag:
        e->kind = HUB_EV_READING;
        e->sensor = hub_client_from_pb(&m->body.reading.id, openride_link_SensorType_SENSOR_TYPE_UNSPECIFIED);
        e->u.reading.t_ms = m->body.reading.t_ms;
        reading(&m->body.reading, &e->u.reading.r);
        return true;
    case openride_hub_HubMsg_radar_tag:
        e->kind = HUB_EV_RADAR;
        e->sensor = hub_client_from_pb(&m->body.radar.id, openride_link_SensorType_SENSOR_RADAR);
        e->u.radar.t_ms = m->body.radar.t_ms;
        radar(&m->body.radar, &e->u.radar.snap);
        return true;
    case openride_hub_HubMsg_fault_tag:
        e->kind = HUB_EV_FAULT;
        e->u.fault.code = m->body.fault.code;
        e->u.fault.detail = m->body.fault.detail;
        return true;
    default:
        c->skipped++;
        return false;
    }
}

void hub_client_feed(hub_client_t *c, const uint8_t *b, size_t n, hub_ev_fn fn, void *ctx)
{
    for (size_t k = 0; k < n; k++) {
        if (!hub_rx_byte(&c->rx, b[k])) continue;
        if (c->rx.type != HUB_FRAME_MSG) { c->skipped++; continue; }
        openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
        if (!hub_wire_read_hub(c->rx.buf, c->rx.len, &m)) { c->undecodable++; continue; }
        hub_ev_t e;
        if (convert(c, &m, &e)) fn(ctx, &e);
    }
}

static size_t out_main(openride_hub_MainMsg *m, uint32_t req, uint8_t *out, size_t cap)
{
    m->req = req;
    return hub_wire_main(m, out, cap);
}

size_t hub_client_get_info(uint32_t req, uint8_t *out, size_t cap)
{
    openride_hub_MainMsg m = openride_hub_MainMsg_init_zero;
    m.which_body = openride_hub_MainMsg_get_info_tag;
    m.body.get_info.proto_version = HUB_PROTO_VERSION;
    return out_main(&m, req, out, cap);
}

size_t hub_client_set_ant_key(uint32_t req, const uint8_t key[8], uint8_t *out, size_t cap)
{
    openride_hub_MainMsg m = openride_hub_MainMsg_init_zero;
    m.which_body = openride_hub_MainMsg_set_ant_key_tag;
    memcpy(m.body.set_ant_key.key, key, 8);
    return out_main(&m, req, out, cap);
}

size_t hub_client_scan(uint32_t req, bool start, bool ant, bool ble, uint32_t timeout_s, uint8_t *out, size_t cap)
{
    openride_hub_MainMsg m = openride_hub_MainMsg_init_zero;
    if (start) {
        m.which_body = openride_hub_MainMsg_scan_start_tag;
        m.body.scan_start.ant = ant;
        m.body.scan_start.ble = ble;
        m.body.scan_start.timeout_s = timeout_s;
    } else {
        m.which_body = openride_hub_MainMsg_scan_stop_tag;
    }
    return out_main(&m, req, out, cap);
}

size_t hub_client_set_sensors(uint32_t req, const hub_sensor_ref_t *list, int n, uint8_t *out, size_t cap)
{
    openride_hub_MainMsg m = openride_hub_MainMsg_init_zero;
    m.which_body = openride_hub_MainMsg_set_sensors_tag;
    if (n < 0 || n > (int)(sizeof m.body.set_sensors.sensors / sizeof m.body.set_sensors.sensors[0])) return 0;
    m.body.set_sensors.sensors_count = (pb_size_t)n;
    for (int k = 0; k < n; k++) {
        openride_hub_WantedSensor *w = &m.body.set_sensors.sensors[k];
        w->has_id = true;
        w->id = hub_client_to_pb(&list[k]);
        w->type = list[k].type;
    }
    return out_main(&m, req, out, cap);
}

size_t hub_client_power(uint32_t req, openride_hub_PowerMode mode, uint8_t *out, size_t cap)
{
    openride_hub_MainMsg m = openride_hub_MainMsg_init_zero;
    m.which_body = openride_hub_MainMsg_power_tag;
    m.body.power.mode = mode;
    return out_main(&m, req, out, cap);
}
