#include "hubctl.h"
#include <string.h>

/* One of each, as the D52M's wildcard channels and the 57X's BLE central took them before the pairing list. */
static const openride_link_SensorType adopt[] = {
    openride_link_SensorType_SENSOR_HEART_RATE, openride_link_SensorType_SENSOR_POWER,
    openride_link_SensorType_SENSOR_SPEED_CADENCE, openride_link_SensorType_SENSOR_SPEED,
    openride_link_SensorType_SENSOR_CADENCE, openride_link_SensorType_SENSOR_RADAR,
};

void hubctl_init(hubctl_t *h, const uint8_t key[8])
{
    memset(h, 0, sizeof *h);
    if (key) { h->has_key = true; memcpy(h->key, key, 8); }
}

static bool same(const sens_id_t *a, const sens_id_t *b) { return !memcmp(a, b, sizeof *a); }
static bool for_hub(const hub_sensor_ref_t *s) { return HUBCTL_BLE_ON_HUB || s->id.transport == SENS_ANT; }

static int find(const hubctl_t *h, const sens_id_t *id)
{
    for (int i = 0; i < h->n; i++)
        if (same(&h->list[i].id, id)) return i;
    return -1;
}

static void links_down(hubctl_t *h, const hubctl_io_t *io)
{
    for (int i = 0; i < h->n; i++)
        if (h->up[i]) { h->up[i] = false; io->link(io->ctx, &h->list[i].id, false); }
}

static void put(hubctl_t *h, size_t n, const hubctl_io_t *io)
{
    if (n) io->write(io->ctx, h->buf, n);
}

static uint32_t next_req(hubctl_t *h) { return ++h->req ? h->req : ++h->req; }   /* 0 asks for no reply */

static void send_list(hubctl_t *h, const hubctl_io_t *io)
{
    hub_sensor_ref_t l[HUBCTL_MAX];
    int n = 0;
    for (int i = 0; i < h->n; i++)
        if (for_hub(&h->list[i])) l[n++] = h->list[i];
    put(h, hub_client_set_sensors(next_req(h), l, n, h->buf, sizeof h->buf), io);
}

void hubctl_reset(hubctl_t *h, const hubctl_io_t *io)
{
    links_down(h, io);
    h->synced = h->ant = h->scanning = false;
}

void hubctl_probe(hubctl_t *h, const hubctl_io_t *io) { put(h, hub_client_get_info(next_req(h), h->buf, sizeof h->buf), io); }

bool hubctl_set_list(hubctl_t *h, const hub_sensor_ref_t *list, int n, const hubctl_io_t *io)
{
    if (n < 0 || n > HUBCTL_MAX) return false;
    for (int i = 0; i < h->n; i++)                      /* a sensor taken off the list is no longer up */
        if (h->up[i]) {
            bool kept = false;
            for (int k = 0; k < n && !kept; k++) kept = same(&list[k].id, &h->list[i].id);
            if (!kept) io->link(io->ctx, &h->list[i].id, false);
        }
    bool up[HUBCTL_MAX] = { 0 };
    for (int k = 0; k < n; k++) {
        int i = find(h, &list[k].id);
        up[k] = i >= 0 && h->up[i];
    }
    memcpy(h->list, list, (size_t)n * sizeof *list);
    memcpy(h->up, up, sizeof up);
    h->n = n;
    if (h->synced) send_list(h, io);
    return true;
}

static bool missing(const hubctl_t *h, openride_link_SensorType t)
{
    for (int i = 0; i < h->n; i++)
        if (h->list[i].type == t) return false;
    return true;
}

static bool any_missing(const hubctl_t *h)
{
    for (size_t k = 0; k < sizeof adopt / sizeof adopt[0]; k++)
        if (missing(h, adopt[k])) return true;
    return false;
}

static void sync(hubctl_t *h, const hub_ev_t *e, const hubctl_io_t *io)
{
    links_down(h, io);
    h->ant = h->has_key && e->u.info.ant_available;
    if (h->ant) put(h, hub_client_set_ant_key(next_req(h), h->key, h->buf, sizeof h->buf), io);
    send_list(h, io);
    h->synced = true;
    h->scanning = false;                                /* a started hub is not scanning */
    h->scan_after_ms = 0;
}

static void found(hubctl_t *h, const hub_ev_t *e, const hubctl_io_t *io)
{
    const hub_sensor_ref_t *s = &e->sensor;
    bool wanted = false;
    for (size_t k = 0; k < sizeof adopt / sizeof adopt[0]; k++) wanted |= adopt[k] == s->type;
    if (!wanted || !for_hub(s) || (s->id.transport == SENS_ANT && !h->ant) || !missing(h, s->type) || find(h, &s->id) >= 0
        || h->n == HUBCTL_MAX) return;
    h->list[h->n] = *s;
    h->up[h->n++] = false;
    send_list(h, io);
    if (!any_missing(h)) put(h, hub_client_scan(next_req(h), false, false, false, 0, h->buf, sizeof h->buf), io);
}

void hubctl_event(hubctl_t *h, const hub_ev_t *e, uint32_t now, const hubctl_io_t *io)
{
    switch (e->kind) {
    case HUB_EV_INFO:
        if (!e->u.info.compatible) { hubctl_reset(h, io); return; }
        if (e->u.info.boot || !h->synced || (h->ant && !e->u.info.ant_key_set)) sync(h, e, io);
        return;
    case HUB_EV_RESULT:
        if (h->scanning && e->req == h->scan_req && e->u.result != openride_hub_ResultCode_RESULT_OK) {
            h->scanning = false;
            h->scan_after_ms = now + HUBCTL_SCAN_RETRY_MS;
        }
        return;
    case HUB_EV_SCAN:
        if (!e->u.scanning && h->scanning) { h->scanning = false; h->scan_after_ms = now + HUBCTL_SCAN_RETRY_MS; }
        return;
    case HUB_EV_FOUND:
        if (h->synced) found(h, e, io);
        return;
    case HUB_EV_LINK: {
        int i = find(h, &e->sensor.id);
        bool up = e->u.link == openride_hub_LinkStatus_LINK_CONNECTED;
        if (i < 0 || h->up[i] == up) return;
        h->up[i] = up;
        io->link(io->ctx, &h->list[i].id, up);
        return;
    }
    default:
        return;
    }
}

void hubctl_tick(hubctl_t *h, uint32_t now, const hubctl_io_t *io)
{
    if (!h->synced || h->scanning || (int32_t)(now - h->scan_after_ms) < 0 || !any_missing(h)) return;
    if (!h->ant && !HUBCTL_BLE_ON_HUB) return;          /* nothing the hub could look for */
    h->scan_req = next_req(h);
    h->scanning = true;
    put(h, hub_client_scan(h->scan_req, true, h->ant, HUBCTL_BLE_ON_HUB, 0, h->buf, sizeof h->buf), io);
}
