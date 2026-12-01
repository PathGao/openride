/* The hub logic (app/src/hub.c) against stub radios, talking to the main-side client (host/hub_client.c) through
 * real frames in both directions: discover -> pair -> readings, a hub reset with the list sent again, list changes,
 * power modes, and the guards on late radio events. Concurrent ANT/BLE timing on the chip is out of scope (no radio).
 *
 * Pages follow the layouts firmware/core/antp.c decodes (openant, MIT); BLE payloads follow the GATT HRS/CSCS
 * specifications and the Varia V1 layout in core/radar.h. The ANT+ key is a dummy. */
#include <string.h>
#include "check.h"
#include "hub.h"
#include "hub_client.h"

/* ---- stub air ---- */

typedef struct { hub_ant_id_t id; uint8_t page[8]; bool on; int8_t rssi; } ant_dev_t;
typedef struct { uint8_t addr[6]; openride_link_SensorType type; const char *name; bool on; uint8_t d[16]; uint8_t n; } ble_dev_t;

enum { N_ANT = 3, N_BLE = 3 };
static ant_dev_t ant_dev[N_ANT];
static ble_dev_t ble_dev[N_BLE];

static struct {
    bool open[HUB_ANT_CHANNELS];
    hub_ant_cfg_t cfg[HUB_ANT_CHANNELS];
    int closing[HUB_ANT_CHANNELS * 2], n_closing;   /* EVENT_CHANNEL_CLOSED still to come */
    bool key;
    bool scanning;
    int connecting;                                 /* ble_dev index, -1 none */
    bool up[N_BLE];
    int downs[N_BLE * 2], n_downs;
    bool off;
    int opens;
} air;

/* main <- hub bytes */
static uint8_t wire[1 << 16];
static size_t wire_n;

static void io_send(void *ctx, const openride_hub_HubMsg *m)
{
    size_t n = hub_wire_hub(m, wire + wire_n, sizeof wire - wire_n);
    CHECK(n > 0);
    wire_n += n;
}
static bool io_key(void *ctx, const uint8_t key[8]) { air.key = true; return true; }
static bool io_open(void *ctx, uint8_t ch, const hub_ant_cfg_t *c)
{
    CHECK(!air.open[ch]);                            /* never reuse a channel the stack has not closed */
    CHECK(air.key);
    air.open[ch] = true;
    air.cfg[ch] = *c;
    air.opens++;
    return true;
}
static void io_close(void *ctx, uint8_t ch) { air.closing[air.n_closing++] = ch; }
static bool io_scan(void *ctx, bool on) { air.scanning = on; return true; }
static int ble_find(const uint8_t a[6])
{
    for (int i = 0; i < N_BLE; i++)
        if (!memcmp(ble_dev[i].addr, a, 6)) return i;
    return -1;
}
static bool io_connect(void *ctx, const uint8_t a[6], bool random, openride_link_SensorType t)
{
    CHECK(air.connecting < 0);                       /* one connection attempt at a time */
    air.connecting = ble_find(a);
    return air.connecting >= 0;
}
static void io_disconnect(void *ctx, const uint8_t a[6])
{
    int i = ble_find(a);
    if (i == air.connecting) air.connecting = -1;
    if (i >= 0 && air.up[i]) { air.up[i] = false; air.downs[air.n_downs++] = i; }
}
static void io_off(void *ctx) { air.off = true; }

static const hub_io_t IO = { NULL, io_send, io_key, io_open, io_close, io_scan, io_connect, io_disconnect, io_off };

static bool matches(hub_ant_id_t want, hub_ant_id_t d)
{
    return (!want.num || want.num == d.num) && want.type == d.type && (!want.trans || want.trans == d.trans);
}

/* One radio period: deliver closes and drops, then pages, adverts, connection results and notifications. */
static void air_step(hub_t *h, uint32_t now)
{
    while (air.n_closing) {
        int ch = air.closing[--air.n_closing];
        air.open[ch] = false;
        hub_ant_closed(h, (uint8_t)ch, now);
    }
    while (air.n_downs) hub_ble_down(h, ble_dev[air.downs[--air.n_downs]].addr, now);
    for (int ch = 0; ch < HUB_ANT_CHANNELS; ch++) {
        if (!air.open[ch]) continue;
        for (int d = 0; d < N_ANT; d++) {
            ant_dev_t *a = &ant_dev[d];
            bool excluded = false;
            for (int k = 0; k < air.cfg[ch].n_exclude; k++)
                excluded |= air.cfg[ch].exclude[k].num == a->id.num && air.cfg[ch].exclude[k].type == a->id.type;
            if (a->on && !excluded && matches(air.cfg[ch].id, a->id)) { hub_ant_rx(h, (uint8_t)ch, a->page, a->id, a->rssi, now); break; }
        }
    }
    if (air.scanning)
        for (int i = 0; i < N_BLE; i++)
            if (ble_dev[i].on) hub_ble_adv(h, ble_dev[i].addr, true, -60, ble_dev[i].type, ble_dev[i].name, now);
    if (air.connecting >= 0) {
        int i = air.connecting;
        air.connecting = -1;
        air.up[i] = ble_dev[i].on;
        hub_ble_up(h, ble_dev[i].addr, ble_dev[i].on, now);
    }
    for (int i = 0; i < N_BLE; i++)
        if (air.up[i]) hub_ble_data(h, ble_dev[i].addr, ble_dev[i].d, ble_dev[i].n, now);
}

/* ---- main side ---- */

static hub_client_t client;
static struct {
    int infos, boots, results, last_result, found, readings, radars;
    hub_sensor_ref_t found_list[16];
    openride_hub_LinkStatus link[8];               /* by test sensor index */
    antp_reading_t reading[8];
    radar_snap_t radar;
    bool scanning;
} mainst;

static const hub_sensor_ref_t *pairs;
static int n_pairs;

static int pair_index(const sens_id_t *id)
{
    for (int i = 0; i < n_pairs; i++)
        if (!memcmp(&pairs[i].id, id, sizeof *id)) return i;
    return -1;
}

static void on_ev(void *ctx, const hub_ev_t *e)
{
    int i;
    switch (e->kind) {
    case HUB_EV_INFO: mainst.infos++; mainst.boots += e->u.info.boot; CHECK(e->u.info.compatible); break;
    case HUB_EV_RESULT: mainst.results++; mainst.last_result = e->u.result; break;
    case HUB_EV_FOUND: if (mainst.found < 16) mainst.found_list[mainst.found] = e->sensor; mainst.found++; break;
    case HUB_EV_SCAN: mainst.scanning = e->u.scanning; break;
    case HUB_EV_LINK: if ((i = pair_index(&e->sensor.id)) >= 0) mainst.link[i] = e->u.link; break;
    case HUB_EV_READING: mainst.readings++; if ((i = pair_index(&e->sensor.id)) >= 0) mainst.reading[i] = e->u.reading.r; break;
    case HUB_EV_RADAR: mainst.radars++; mainst.radar = e->u.radar.snap; break;
    default: break;
    }
}

/* hub -> main */
static void pump(void)
{
    hub_client_feed(&client, wire, wire_n, on_ev, NULL);
    wire_n = 0;
}

/* main -> hub: the frame goes through the hub's receiver as on the UART */
static void to_hub(hub_t *h, const uint8_t *f, size_t n, uint32_t now)
{
    static hub_rx_t rx;
    CHECK(n > 0);
    for (size_t k = 0; k < n; k++) {
        if (!hub_rx_byte(&rx, f[k])) continue;
        openride_hub_MainMsg m = openride_hub_MainMsg_init_zero;
        CHECK(hub_wire_read_main(rx.buf, rx.len, &m));
        hub_main(h, &m, now);
    }
    pump();
}

static void run(hub_t *h, uint32_t *now, int steps)
{
    for (int i = 0; i < steps; i++) {
        *now += 250;
        hub_tick(h, *now);
        air_step(h, *now);
        pump();
    }
}

/* ---- the sensors ---- */

static const uint8_t KEY[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
enum { HR_ANT, PWR_ANT, RADAR_ANT, HR_BLE, CSC_BLE, RADAR_BLE };

static void world_init(void)
{
    memset(&air, 0, sizeof air);
    air.connecting = -1;
    ant_dev[0] = (ant_dev_t){ { 0x1234, ANTP_HR, 1 }, { 4, 0, 0, 0, 0, 0, 0, 150 }, true, -50 };
    ant_dev[1] = (ant_dev_t){ { 0x0222, ANTP_POWER, 5 }, { 0x10, 1, 0xFF, 90, 0, 0, 0x2C, 0x01 }, true, -55 };   /* 300 W, 90 rpm */
    /* radar page 48: slot 0 threat 1, side 2 (left), range 32 x 3.125 m, closing 3 x 3.04 m/s */
    ant_dev[2] = (ant_dev_t){ { 0x0777, ANTP_RADAR, 1 }, { 48, 1, 2, 32, 0, 0, 3, 0 }, true, -70 };
    ble_dev[0] = (ble_dev_t){ { 0x11, 0x22, 0x33, 0x44, 0x55, 0xC6 }, openride_link_SensorType_SENSOR_HEART_RATE, "HRM-Pro",
                             true, { 0x00, 132 }, 2 };
    ble_dev[1] = (ble_dev_t){ { 0x21, 0x22, 0x33, 0x44, 0x55, 0xC6 }, openride_link_SensorType_SENSOR_SPEED_CADENCE, "CSC",
                             true, { 0x03, 10, 0, 0, 0, 0x00, 0x04, 7, 0, 0x00, 0x08 }, 11 };
    ble_dev[2] = (ble_dev_t){ { 0x31, 0x22, 0x33, 0x44, 0x55, 0xC6 }, openride_link_SensorType_SENSOR_RADAR, "RTL515",
                             true, { 9, 0x85, 40, 0 }, 4 };
    memset(&mainst, 0, sizeof mainst);
    hub_client_init(&client);
    wire_n = 0;
}

static hub_sensor_ref_t ref_ant(int d)
{
    return (hub_sensor_ref_t){ sens_ant_id(ant_dev[d].id.num, ant_dev[d].id.type, ant_dev[d].id.trans), false,
                               hub_sensor_type(ant_dev[d].id.type) };
}
static hub_sensor_ref_t ref_ble(int d)
{
    hub_sensor_ref_t r = { { SENS_BLE, { 0 } }, true, ble_dev[d].type };
    memcpy(r.id.a, ble_dev[d].addr, 6);
    return r;
}

static uint8_t f[HUB_WIRE_MAX];

/* Boot, key, scan both radios, pick everything found, readings arrive as core structures. */
static void discover_pair_read(void)
{
    static hub_t h;
    uint32_t now = 1000;
    world_init();
    hub_init(&h, &IO, true, openride_hub_ResetReason_RESET_POWER_ON);
    hub_start(&h, now);
    pump();
    CHECK_EQ(mainst.boots, 1);

    to_hub(&h, f, hub_client_get_info(1, f, sizeof f), now);
    CHECK_EQ(mainst.infos, 2);
    /* scanning ANT+ before the key is refused */
    to_hub(&h, f, hub_client_scan(2, true, true, true, 10, f, sizeof f), now);
    CHECK_EQ(mainst.last_result, openride_hub_ResultCode_RESULT_NO_ANT_KEY);
    CHECK(!air.scanning && air.opens == 0);

    to_hub(&h, f, hub_client_set_ant_key(3, KEY, f, sizeof f), now);
    CHECK_EQ(mainst.last_result, openride_hub_ResultCode_RESULT_OK);
    to_hub(&h, f, hub_client_scan(4, true, true, true, 10, f, sizeof f), now);
    CHECK_EQ(mainst.last_result, openride_hub_ResultCode_RESULT_OK);
    CHECK(mainst.scanning && air.scanning);
    run(&h, &now, 8);
    CHECK_EQ(mainst.found, N_ANT + N_BLE);           /* each device once, though heard every step */
    run(&h, &now, 40);                               /* 10 s timeout */
    CHECK(!mainst.scanning && !air.scanning);
    for (int c = 0; c < HUB_ANT_CHANNELS; c++) CHECK(!air.open[c]);

    /* the main controller decides to keep all six and sends the list */
    static hub_sensor_ref_t list[6];
    for (int i = 0; i < 3; i++) { list[i] = ref_ant(i); list[3 + i] = ref_ble(i); }
    pairs = list;
    n_pairs = 6;
    for (int i = 0; i < 6; i++) {                    /* every one of them was among the found */
        bool seen = false;
        for (int k = 0; k < mainst.found; k++) seen |= !memcmp(&mainst.found_list[k].id, &list[i].id, sizeof list[i].id);
        CHECK(seen);
    }
    to_hub(&h, f, hub_client_set_sensors(5, list, 6, f, sizeof f), now);
    CHECK_EQ(mainst.last_result, openride_hub_ResultCode_RESULT_OK);
    run(&h, &now, 6);
    for (int i = 0; i < 6; i++) CHECK_EQ(mainst.link[i], openride_hub_LinkStatus_LINK_CONNECTED);

    CHECK(mainst.reading[HR_ANT].has_hr && mainst.reading[HR_ANT].hr_bpm == 150);
    CHECK(mainst.reading[PWR_ANT].has_power && mainst.reading[PWR_ANT].power_w == 300);
    CHECK(mainst.reading[PWR_ANT].has_cadence_rpm && mainst.reading[PWR_ANT].cadence_rpm == 90);
    CHECK(mainst.reading[HR_BLE].has_hr && mainst.reading[HR_BLE].hr_bpm == 132);
    const sensor_meas_t *m = &mainst.reading[CSC_BLE].m;
    CHECK(m->has_wheel && m->wheel_revs == 10 && m->wheel_evt == 1024 && m->has_crank && m->crank_revs == 7 && m->crank_evt == 2048);
    CHECK(mainst.radars > 0 && mainst.radar.connected);
}

/* The hub resets: it forgets the key and the list and says so; the main controller sends both again and every
 * sensor comes back. */
static void reset_restores(void)
{
    static hub_t h;
    uint32_t now = 1000;
    world_init();
    static hub_sensor_ref_t list[4];
    list[0] = ref_ant(HR_ANT); list[1] = ref_ant(PWR_ANT); list[2] = ref_ble(0); list[3] = ref_ble(1);
    pairs = list;
    n_pairs = 4;
    hub_init(&h, &IO, true, openride_hub_ResetReason_RESET_POWER_ON);
    hub_start(&h, now);
    pump();
    to_hub(&h, f, hub_client_set_ant_key(1, KEY, f, sizeof f), now);
    to_hub(&h, f, hub_client_set_sensors(2, list, 4, f, sizeof f), now);
    run(&h, &now, 6);
    for (int i = 0; i < 4; i++) CHECK_EQ(mainst.link[i], openride_hub_LinkStatus_LINK_CONNECTED);

    /* watchdog reset: the radios drop everything, a fresh hub boots */
    memset(&air, 0, sizeof air);
    air.connecting = -1;
    memset(mainst.link, 0, sizeof mainst.link);
    memset(mainst.reading, 0, sizeof mainst.reading);
    int boots = mainst.boots;
    hub_init(&h, &IO, true, openride_hub_ResetReason_RESET_WATCHDOG);
    hub_start(&h, now);
    pump();
    CHECK_EQ(mainst.boots, boots + 1);
    int readings = mainst.readings;
    run(&h, &now, 4);
    CHECK_EQ(mainst.readings, readings);             /* nothing is open: the hub keeps no list */
    for (int c = 0; c < HUB_ANT_CHANNELS; c++) CHECK(!air.open[c]);
    CHECK(air.connecting < 0);

    /* what the main controller does on boot = true */
    to_hub(&h, f, hub_client_set_ant_key(3, KEY, f, sizeof f), now);
    to_hub(&h, f, hub_client_set_sensors(4, list, 4, f, sizeof f), now);
    run(&h, &now, 6);
    for (int i = 0; i < 4; i++) CHECK_EQ(mainst.link[i], openride_hub_LinkStatus_LINK_CONNECTED);
    CHECK(mainst.reading[0].hr_bpm == 150 && mainst.reading[2].hr_bpm == 132);
}

/* A shorter list closes what left it and leaves the rest untouched; a pairing before the key is refused. */
static void list_changes(void)
{
    static hub_t h;
    uint32_t now = 1000;
    world_init();
    static hub_sensor_ref_t list[3];
    list[0] = ref_ant(HR_ANT); list[1] = ref_ble(0); list[2] = ref_ble(1);
    pairs = list;
    n_pairs = 3;
    hub_init(&h, &IO, true, openride_hub_ResetReason_RESET_POWER_ON);
    to_hub(&h, f, hub_client_set_sensors(1, list, 3, f, sizeof f), now);
    CHECK_EQ(mainst.last_result, openride_hub_ResultCode_RESULT_NO_ANT_KEY);
    to_hub(&h, f, hub_client_set_sensors(2, list + 1, 2, f, sizeof f), now);   /* BLE only: fine without a key */
    CHECK_EQ(mainst.last_result, openride_hub_ResultCode_RESULT_OK);
    to_hub(&h, f, hub_client_set_ant_key(3, KEY, f, sizeof f), now);
    to_hub(&h, f, hub_client_set_sensors(4, list, 3, f, sizeof f), now);
    run(&h, &now, 6);
    for (int i = 0; i < 3; i++) CHECK_EQ(mainst.link[i], openride_hub_LinkStatus_LINK_CONNECTED);
    int opens = air.opens;

    to_hub(&h, f, hub_client_set_sensors(5, list + 1, 1, f, sizeof f), now);   /* keep only BLE HR */
    run(&h, &now, 2);
    for (int c = 0; c < HUB_ANT_CHANNELS; c++) CHECK(!air.open[c]);
    CHECK(air.up[0] && !air.up[1]);
    CHECK_EQ(air.opens, opens);
    CHECK_EQ(mainst.link[1], openride_hub_LinkStatus_LINK_CONNECTED);   /* never reported down */
}

/* Late radio events: a page on a channel being closed, a connection result for a sensor removed meanwhile. */
static void late_events(void)
{
    static hub_t h;
    uint32_t now = 1000;
    world_init();
    static hub_sensor_ref_t list[2];
    list[0] = ref_ant(HR_ANT); list[1] = ref_ble(0);
    pairs = list;
    n_pairs = 2;
    hub_init(&h, &IO, true, openride_hub_ResetReason_RESET_POWER_ON);
    to_hub(&h, f, hub_client_set_ant_key(1, KEY, f, sizeof f), now);
    to_hub(&h, f, hub_client_set_sensors(2, list, 2, f, sizeof f), now);
    hub_tick(&h, now);                                /* BLE connect goes out */
    CHECK(air.connecting == 0);
    int readings = mainst.readings;

    to_hub(&h, f, hub_client_set_sensors(3, NULL, 0, f, sizeof f), now);
    /* before the stack reports the close: the old channel's page and the old connection result */
    hub_ant_rx(&h, 0, ant_dev[0].page, ant_dev[0].id, -50, now);
    hub_ble_up(&h, ble_dev[0].addr, true, now);
    pump();
    CHECK_EQ(mainst.readings, readings);
    CHECK(h.dropped >= 2);
    run(&h, &now, 4);
    CHECK_EQ(mainst.readings, readings);
    for (int c = 0; c < HUB_ANT_CHANNELS; c++) CHECK(!air.open[c]);

    /* idled while a connection is in flight: the late success is hung up and the sensor stays idle */
    to_hub(&h, f, hub_client_set_sensors(4, list + 1, 1, f, sizeof f), now);
    hub_tick(&h, now);
    CHECK(air.connecting == 0);
    to_hub(&h, f, hub_client_power(5, openride_hub_PowerMode_POWER_IDLE, f, sizeof f), now);
    air.connecting = -1;
    air.up[0] = true;                                 /* the link layer finished connecting anyway */
    hub_ble_up(&h, ble_dev[0].addr, true, now);
    pump();
    CHECK(!air.up[0]);
    CHECK_EQ(mainst.link[1], openride_hub_LinkStatus_LINK_IDLE);
}

/* Search timeout reopens later; go-to-search shows as searching; IDLE closes everything, ACTIVE brings it back,
 * OFF answers and then powers off. */
static void timeouts_and_power(void)
{
    static hub_t h;
    uint32_t now = 1000;
    world_init();
    static hub_sensor_ref_t list[2];
    list[0] = ref_ant(HR_ANT); list[1] = ref_ble(0);
    pairs = list;
    n_pairs = 2;
    hub_init(&h, &IO, true, openride_hub_ResetReason_RESET_POWER_ON);
    to_hub(&h, f, hub_client_set_ant_key(1, KEY, f, sizeof f), now);
    to_hub(&h, f, hub_client_set_sensors(2, list, 2, f, sizeof f), now);
    run(&h, &now, 4);
    CHECK_EQ(mainst.link[0], openride_hub_LinkStatus_LINK_CONNECTED);

    hub_ant_search(&h, 0, now);
    pump();
    CHECK_EQ(mainst.link[0], openride_hub_LinkStatus_LINK_SEARCHING);
    ant_dev[0].on = false;
    air.open[0] = false;                              /* stack: search timeout closes the channel */
    hub_ant_closed(&h, 0, now);
    pump();
    int opens = air.opens;
    run(&h, &now, HUB_ANT_RETRY_MS / 250 - 1);
    CHECK_EQ(air.opens, opens);
    run(&h, &now, 2);
    CHECK_EQ(air.opens, opens + 1);
    ant_dev[0].on = true;
    run(&h, &now, 2);
    CHECK_EQ(mainst.link[0], openride_hub_LinkStatus_LINK_CONNECTED);

    /* BLE drop: reconnect after the back-off */
    ble_dev[0].on = false;
    io_disconnect(NULL, ble_dev[0].addr);
    run(&h, &now, 2);
    CHECK_EQ(mainst.link[1], openride_hub_LinkStatus_LINK_SEARCHING);
    ble_dev[0].on = true;
    run(&h, &now, HUB_BLE_RETRY_MS / 250 + 2);
    CHECK_EQ(mainst.link[1], openride_hub_LinkStatus_LINK_CONNECTED);

    to_hub(&h, f, hub_client_power(3, openride_hub_PowerMode_POWER_IDLE, f, sizeof f), now);
    run(&h, &now, 2);
    CHECK_EQ(mainst.link[0], openride_hub_LinkStatus_LINK_IDLE);
    CHECK_EQ(mainst.link[1], openride_hub_LinkStatus_LINK_IDLE);
    for (int c = 0; c < HUB_ANT_CHANNELS; c++) CHECK(!air.open[c]);
    CHECK(!air.up[0]);
    to_hub(&h, f, hub_client_scan(4, true, false, true, 0, f, sizeof f), now);
    CHECK_EQ(mainst.last_result, openride_hub_ResultCode_RESULT_BAD_REQUEST);   /* no scanning while idle */

    to_hub(&h, f, hub_client_power(5, openride_hub_PowerMode_POWER_ACTIVE, f, sizeof f), now);
    run(&h, &now, 4);
    CHECK_EQ(mainst.link[0], openride_hub_LinkStatus_LINK_CONNECTED);
    CHECK_EQ(mainst.link[1], openride_hub_LinkStatus_LINK_CONNECTED);

    int results = mainst.results;
    to_hub(&h, f, hub_client_power(6, openride_hub_PowerMode_POWER_OFF, f, sizeof f), now);
    CHECK_EQ(mainst.results, results + 1);
    CHECK(air.off);
}

/* Unknown bodies get UNSUPPORTED (light control is not implemented in v1); req 0 gets no reply. */
static void unsupported(void)
{
    static hub_t h;
    world_init();
    hub_init(&h, &IO, true, openride_hub_ResetReason_RESET_POWER_ON);
    openride_hub_MainMsg m = openride_hub_MainMsg_init_zero;
    m.req = 9;
    m.which_body = openride_hub_MainMsg_light_tag;
    to_hub(&h, f, hub_wire_main(&m, f, sizeof f), 0);
    CHECK_EQ(mainst.last_result, openride_hub_ResultCode_RESULT_UNSUPPORTED);
    int results = mainst.results;
    m.req = 0;
    to_hub(&h, f, hub_wire_main(&m, f, sizeof f), 0);
    CHECK_EQ(mainst.results, results);
    /* no ANT stack: the key and ANT+ pairing say so */
    hub_init(&h, &IO, false, openride_hub_ResetReason_RESET_POWER_ON);
    to_hub(&h, f, hub_client_set_ant_key(1, KEY, f, sizeof f), 0);
    CHECK_EQ(mainst.last_result, openride_hub_ResultCode_RESULT_RADIO_ERROR);
}

int main(void)
{
    RUN(discover_pair_read);
    RUN(reset_restores);
    RUN(list_changes);
    RUN(late_events);
    RUN(timeouts_and_power);
    RUN(unsupported);
    return DONE();
}
