/* core/hubctl: the pairing list lives on the 57X and goes to the hub again after every hub reset; which sensors the hub
 * gets depends on who connects BLE sensors (OPENRIDE_BLE_SENSORS_57X, CI runs both builds). The hub side is played
 * by real HubMsg frames into hub_client; what the 57X sends is read back as MainMsg frames. The ANT+ key is a dummy. */
#include <string.h>
#include "check.h"
#include "hubctl.h"

static const uint8_t KEY[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };

/* ---- 57X -> hub ---- */
static openride_hub_MainMsg sent[16];
static int n_sent;
static hub_rx_t rx;

static void w(void *ctx, const uint8_t *b, size_t n)
{
    for (size_t k = 0; k < n; k++) {
        if (!hub_rx_byte(&rx, b[k])) continue;
        CHECK(n_sent < 16);
        if (n_sent < 16) CHECK(hub_wire_read_main(rx.buf, rx.len, &sent[n_sent++]));
    }
}

/* ---- links reported ---- */
static sens_id_t link_id[16];
static bool link_up[16];
static int n_link;
static void l(void *ctx, const sens_id_t *id, bool up)
{
    if (n_link < 16) { link_id[n_link] = *id; link_up[n_link++] = up; }
}

static const hubctl_io_t IO = { NULL, w, l };
static void clear(void) { n_sent = n_link = 0; }

/* ---- hub -> 57X ---- */
static hubctl_t h;
static hub_client_t cl;
static uint32_t now;
static void on_ev(void *ctx, const hub_ev_t *e) { hubctl_event(&h, e, now, &IO); }
static void hub_says(openride_hub_HubMsg *m)
{
    uint8_t b[HUB_WIRE_MAX];
    size_t n = hub_wire_hub(m, b, sizeof b);
    CHECK(n > 0);
    hub_client_feed(&cl, b, n, on_ev, NULL);
}
static void info(uint32_t req, bool ant, bool key_set, uint32_t proto)
{
    openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
    m.req = req;
    m.which_body = openride_hub_HubMsg_info_tag;
    m.body.info.proto_version = proto;
    m.body.info.min_proto_version = 1;
    m.body.info.ant_available = ant;
    m.body.info.ant_key_set = key_set;
    m.body.info.max_sensors = HUBCTL_MAX;
    hub_says(&m);
}
static void link_state(const hub_sensor_ref_t *s, openride_hub_LinkStatus st)
{
    openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
    m.which_body = openride_hub_HubMsg_link_tag;
    m.body.link.has_id = true;
    m.body.link.id = hub_client_to_pb(s);
    m.body.link.status = st;
    hub_says(&m);
}
static void found(const hub_sensor_ref_t *s)
{
    openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
    m.which_body = openride_hub_HubMsg_found_tag;
    m.body.found.has_id = true;
    m.body.found.id = hub_client_to_pb(s);
    m.body.found.type = s->type;
    hub_says(&m);
}
static void result(uint32_t req, openride_hub_ResultCode c)
{
    openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
    m.req = req;
    m.which_body = openride_hub_HubMsg_result_tag;
    m.body.result.code = c;
    hub_says(&m);
}
static void scan_state(bool on)
{
    openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
    m.which_body = openride_hub_HubMsg_scan_tag;
    m.body.scan.scanning = on;
    hub_says(&m);
}

static void start(const uint8_t *key)
{
    hubctl_init(&h, key);
    hub_client_init(&cl);
    hub_rx_init(&rx);
    now = 0;
    clear();
}

static const hub_sensor_ref_t BLE_HR = { { SENS_BLE, { 1, 2, 3, 4, 5, 6 } }, true, openride_link_SensorType_SENSOR_HEART_RATE };
static const hub_sensor_ref_t BLE_HR2 = { { SENS_BLE, { 6, 6, 6, 6, 6, 6 } }, false, openride_link_SensorType_SENSOR_HEART_RATE };
static hub_sensor_ref_t ant(uint16_t num, uint8_t type, openride_link_SensorType t) { return (hub_sensor_ref_t){ sens_ant_id(num, type, 5), false, t }; }

static bool listed(const openride_hub_MainMsg *m, const hub_sensor_ref_t *s)
{
    openride_hub_SensorId id = hub_client_to_pb(s);
    for (pb_size_t k = 0; k < m->body.set_sensors.sensors_count; k++) {
        const openride_hub_SensorId *x = &m->body.set_sensors.sensors[k].id;
        if (x->transport == id.transport && x->address.size == id.address.size && !memcmp(x->address.bytes, id.address.bytes, id.address.size)
            && x->ant_device_number == id.ant_device_number && x->ant_device_type == id.ant_device_type) return true;
    }
    return false;
}

/* The list as the hub gets it: every entry with BLE on the hub, ANT+ entries only with BLE on the 57X. */
static void check_list(const openride_hub_MainMsg *m, const hub_sensor_ref_t *l, int n)
{
    CHECK_EQ(m->which_body, openride_hub_MainMsg_set_sensors_tag);
    int want = 0;
    for (int i = 0; i < n; i++) {
        bool to_hub = HUBCTL_BLE_ON_HUB || l[i].id.transport == SENS_ANT;
        want += to_hub;
        CHECK_EQ(listed(m, &l[i]), to_hub);
    }
    CHECK_EQ(m->body.set_sensors.sensors_count, want);
}

/* Nothing goes to a hub that has not said it is there; its boot HubInfo gets the key, then the list. */
static void list_on_boot(void)
{
    start(KEY);
    hub_sensor_ref_t l[2] = { BLE_HR, ant(4321, 11, openride_link_SensorType_SENSOR_POWER) };
    CHECK(hubctl_set_list(&h, l, 2, &IO));
    CHECK_EQ(n_sent, 0);
    info(0, true, false, 1);
    CHECK_EQ(n_sent, 2);
    CHECK_EQ(sent[0].which_body, openride_hub_MainMsg_set_ant_key_tag);
    CHECK(!memcmp(sent[0].body.set_ant_key.key, KEY, 8));
    check_list(&sent[1], l, 2);
    CHECK(sent[0].req && sent[1].req && sent[0].req != sent[1].req);
    /* a later HubInfo of a hub that still has everything: nothing again */
    clear();
    info(7, true, true, 1);
    CHECK_EQ(n_sent, 0);
    /* the list changes while synced: it goes down at once, filtered the same way */
    hub_sensor_ref_t l3[3] = { l[0], l[1], ant(77, 120, openride_link_SensorType_SENSOR_HEART_RATE) };
    CHECK(hubctl_set_list(&h, l3, 3, &IO));
    CHECK_EQ(n_sent, 1);
    check_list(&sent[0], l3, 3);
    hub_sensor_ref_t many[HUBCTL_MAX + 1];
    CHECK(!hubctl_set_list(&h, many, HUBCTL_MAX + 1, &IO));
}

/* The hub resets (watchdog, brown-out, its own crash): every link is reported down and key and list go again. */
static void hub_restart(void)
{
    start(KEY);
    hub_sensor_ref_t pm = ant(4321, 11, openride_link_SensorType_SENSOR_POWER);
    hub_sensor_ref_t l[2] = { BLE_HR, pm };
    hubctl_set_list(&h, l, 2, &IO);
    info(0, true, false, 1);
    clear();
    link_state(&pm, openride_hub_LinkStatus_LINK_CONNECTED);
    link_state(&pm, openride_hub_LinkStatus_LINK_CONNECTED);         /* repeated: reported once */
    CHECK_EQ(n_link, 1);
    CHECK(link_up[0] && !memcmp(&link_id[0], &pm.id, sizeof pm.id));
    hub_sensor_ref_t stranger = ant(9, 120, openride_link_SensorType_SENSOR_HEART_RATE);
    link_state(&stranger, openride_hub_LinkStatus_LINK_CONNECTED);   /* not ours: ignored */
    CHECK_EQ(n_link, 1);

    clear();
    info(0, true, false, 1);                                   /* reset */
    CHECK_EQ(n_link, 1);
    CHECK(!link_up[0]);
    CHECK_EQ(n_sent, 2);
    CHECK_EQ(sent[0].which_body, openride_hub_MainMsg_set_ant_key_tag);
    check_list(&sent[1], l, 2);

    /* a HubInfo in answer that shows the key missing: sent again */
    clear();
    info(9, true, false, 1);
    CHECK_EQ(n_sent, 2);
    CHECK_EQ(sent[0].which_body, openride_hub_MainMsg_set_ant_key_tag);

    /* without an ANT stack the key is not sent, the list still is */
    clear();
    info(0, false, false, 1);
    CHECK_EQ(n_sent, 1);
    check_list(&sent[0], l, 2);
}

/* The 57X resets or power-cycles the hub itself (core/copro): links down, silence until the hub speaks; a 57X that
 * restarted alone gets back in sync from the answer to its GetInfo ping. */
static void supervisor(void)
{
    start(KEY);
    hub_sensor_ref_t pm = ant(4321, 11, openride_link_SensorType_SENSOR_POWER);
    hubctl_set_list(&h, &pm, 1, &IO);
    info(0, true, false, 1);
    link_state(&pm, openride_hub_LinkStatus_LINK_CONNECTED);
    clear();
    hubctl_reset(&h, &IO);
    CHECK(n_link == 1 && !link_up[0]);
    CHECK_EQ(n_sent, 0);
    hubctl_probe(&h, &IO);
    CHECK_EQ(n_sent, 1);
    CHECK_EQ(sent[0].which_body, openride_hub_MainMsg_get_info_tag);
    CHECK_EQ(sent[0].body.get_info.proto_version, HUB_PROTO_VERSION);
    clear();
    info(sent[0].req, true, true, 1);                           /* not a boot, but we are out of sync */
    CHECK_EQ(n_sent, 2);
    check_list(&sent[1], &pm, 1);

    /* an incompatible hub gets nothing */
    start(KEY);
    hubctl_set_list(&h, &pm, 1, &IO);
    info(0, true, false, 99);                                   /* proto 99 >= min 1, but min 1 <= ours: compatible */
    CHECK_EQ(n_sent, 2);
    start(KEY);
    openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
    m.which_body = openride_hub_HubMsg_info_tag;
    m.body.info.proto_version = 5;
    m.body.info.min_proto_version = 5;                          /* needs a newer 57X */
    hub_says(&m);
    CHECK_EQ(n_sent, 0);
    hubctl_tick(&h, 0, &IO);
    CHECK_EQ(n_sent, 0);
}

/* No pairing list yet: a scan stays open and takes the first device of each missing type (BLE ones only when the hub
 * connects BLE), then stops. */
static void adoption(void)
{
    start(KEY);
    hubctl_tick(&h, 0, &IO);
    CHECK_EQ(n_sent, 0);                                       /* not before the hub is there */
    info(0, true, false, 1);
    clear();
    hubctl_tick(&h, 0, &IO);
    CHECK_EQ(n_sent, 1);
    CHECK_EQ(sent[0].which_body, openride_hub_MainMsg_scan_start_tag);
    CHECK(sent[0].body.scan_start.ant);
    CHECK_EQ(sent[0].body.scan_start.ble, HUBCTL_BLE_ON_HUB);
    CHECK_EQ(sent[0].body.scan_start.timeout_s, 0);
    clear();
    hubctl_tick(&h, 100, &IO);
    CHECK_EQ(n_sent, 0);                                       /* one scan at a time */

    found(&BLE_HR);
    if (HUBCTL_BLE_ON_HUB) {
        CHECK_EQ(n_sent, 1);
        check_list(&sent[0], &BLE_HR, 1);
    } else {
        CHECK_EQ(n_sent, 0);
    }
    clear();
    found(&BLE_HR2);                                           /* a second HR strap: the type is taken (hub) */
    hub_sensor_ref_t hr = ant(77, 120, openride_link_SensorType_SENSOR_HEART_RATE);
    found(&hr);                                                /* ANT+ HR: taken only when BLE HR was not */
    CHECK_EQ(n_sent, HUBCTL_BLE_ON_HUB ? 0 : 1);
    clear();
    hub_sensor_ref_t rest[] = { ant(1, 11, openride_link_SensorType_SENSOR_POWER),
                                ant(2, 121, openride_link_SensorType_SENSOR_SPEED_CADENCE),
                                ant(3, 123, openride_link_SensorType_SENSOR_SPEED),
                                ant(4, 122, openride_link_SensorType_SENSOR_CADENCE),
                                ant(5, 40, openride_link_SensorType_SENSOR_RADAR) };
    for (int i = 0; i < 5; i++) found(&rest[i]);
    CHECK_EQ(n_sent, 6);                                       /* a list after each, then the stop */
    CHECK_EQ(sent[4].body.set_sensors.sensors_count, 6);
    CHECK_EQ(sent[5].which_body, openride_hub_MainMsg_scan_stop_tag);
    CHECK_EQ(h.n, 6);
    clear();
    scan_state(false);
    hubctl_tick(&h, 20000, &IO);
    CHECK_EQ(n_sent, 0);                                       /* nothing missing */

    /* a refused scan is asked for again only after the retry time */
    start(KEY);
    info(0, true, false, 1);
    hubctl_tick(&h, 0, &IO);
    uint32_t scan_req = sent[n_sent - 1].req;
    clear();
    now = 50;
    result(scan_req, openride_hub_ResultCode_RESULT_RADIO_ERROR);
    hubctl_tick(&h, 60, &IO);
    CHECK_EQ(n_sent, 0);
    hubctl_tick(&h, 50 + HUBCTL_SCAN_RETRY_MS, &IO);
    CHECK_EQ(n_sent, 1);
    /* a hub reset ends its scan: the next tick asks again */
    clear();
    info(0, true, false, 1);
    clear();
    hubctl_tick(&h, 50 + HUBCTL_SCAN_RETRY_MS, &IO);
    CHECK_EQ(n_sent, 1);
    CHECK_EQ(sent[0].which_body, openride_hub_MainMsg_scan_start_tag);
}

/* Without an ANT+ key the hub only scans BLE, and only when it connects BLE sensors. */
static void no_key(void)
{
    start(NULL);
    info(0, true, false, 1);
    CHECK_EQ(n_sent, 1);                                       /* the (empty) list, no key */
    CHECK_EQ(sent[0].which_body, openride_hub_MainMsg_set_sensors_tag);
    clear();
    hubctl_tick(&h, 0, &IO);
    if (HUBCTL_BLE_ON_HUB) {
        CHECK_EQ(n_sent, 1);
        CHECK(!sent[0].body.scan_start.ant && sent[0].body.scan_start.ble);
    } else {
        CHECK_EQ(n_sent, 0);
    }
    hub_sensor_ref_t hr = ant(77, 120, openride_link_SensorType_SENSOR_HEART_RATE);
    clear();
    found(&hr);                                                /* the hub would refuse it without the key */
    CHECK_EQ(n_sent, 0);
    /* a hub reset is told by its boot HubInfo alone here (no key to miss): the list still goes again */
    hub_sensor_ref_t pm = ant(4321, 11, openride_link_SensorType_SENSOR_POWER);
    hubctl_set_list(&h, &pm, 1, &IO);
    link_state(&pm, openride_hub_LinkStatus_LINK_CONNECTED);
    clear();
    info(9, true, false, 1);                                   /* an answer: in sync, nothing */
    CHECK_EQ(n_sent, 0);
    info(0, true, false, 1);
    CHECK(n_link == 1 && !link_up[0]);
    CHECK_EQ(n_sent, 1);
    check_list(&sent[0], &pm, 1);
}

/* A sensor taken off the list while up is reported down; one that stays keeps its state. */
static void list_change(void)
{
    start(KEY);
    hub_sensor_ref_t a = ant(1, 11, openride_link_SensorType_SENSOR_POWER), b = ant(2, 120, openride_link_SensorType_SENSOR_HEART_RATE);
    hub_sensor_ref_t l[2] = { a, b };
    hubctl_set_list(&h, l, 2, &IO);
    info(0, true, false, 1);
    link_state(&a, openride_hub_LinkStatus_LINK_CONNECTED);
    link_state(&b, openride_hub_LinkStatus_LINK_CONNECTED);
    clear();
    hubctl_set_list(&h, &b, 1, &IO);
    CHECK(n_link == 1 && !link_up[0] && !memcmp(&link_id[0], &a.id, sizeof a.id));
    CHECK(h.up[0]);
    clear();
    link_state(&b, openride_hub_LinkStatus_LINK_SEARCHING);
    CHECK(n_link == 1 && !link_up[0]);
}

int main(void)
{
    printf("BLE sensors on the %s\n", HUBCTL_BLE_ON_HUB ? "hub" : "57X");
    RUN(list_on_boot);
    RUN(hub_restart);
    RUN(supervisor);
    RUN(adoption);
    RUN(no_key);
    RUN(list_change);
    return DONE();
}
