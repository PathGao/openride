/* hub_io_t's BLE half over the Zephyr host as a central only: the hub scans and connects, never advertises, so the
 * phone sees the main controller alone. Per sensor: connect, discover the one characteristic its type uses, subscribe
 * (CCC found by CONFIG_BT_GATT_AUTO_DISCOVER_CCC), then forward notifications. v1 does not bond. */
#include <string.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/kernel.h>
#include "port.h"

#define ST(x) openride_link_SensorType_SENSOR_##x
#define VARIA_SVC BT_UUID_128_ENCODE(0x6a4e3200, 0x667b, 0x11e3, 0x949a, 0x0800200c9a66)
#define VARIA_CHR BT_UUID_128_ENCODE(0x6a4e3203, 0x667b, 0x11e3, 0x949a, 0x0800200c9a66)
static const struct bt_uuid_128 varia_svc = BT_UUID_INIT_128(VARIA_SVC);
static const struct bt_uuid_128 varia_chr = BT_UUID_INIT_128(VARIA_CHR);

typedef struct {
    bool used;
    bt_addr_le_t addr;
    struct bt_conn *conn;
    openride_link_SensorType type;
    struct bt_gatt_discover_params disc;
    struct bt_gatt_discover_params ccc_disc;    /* separate: disc is still in its callback when the CCC search starts */
    struct bt_gatt_subscribe_params sub;
} link_t;

static link_t links[CONFIG_BT_MAX_CONN];

static link_t *by_conn(struct bt_conn *c)
{
    for (int i = 0; i < CONFIG_BT_MAX_CONN; i++)
        if (links[i].used && links[i].conn == c) return &links[i];
    return NULL;
}

static link_t *by_addr(const uint8_t a[6])
{
    for (int i = 0; i < CONFIG_BT_MAX_CONN; i++)
        if (links[i].used && !memcmp(links[i].addr.a.val, a, 6)) return &links[i];
    return NULL;
}

static void post_up(const link_t *l, bool ok)
{
    port_ev_t p = { .kind = EV_BLE_UP };
    memcpy(p.u.up.addr, l->addr.a.val, 6);
    p.u.up.ok = ok;
    port_post(&p);
}

static const struct bt_uuid *chr_uuid(openride_link_SensorType t)
{
    static const struct bt_uuid_16 hr = BT_UUID_INIT_16(0x2A37), csc = BT_UUID_INIT_16(0x2A5B), cp = BT_UUID_INIT_16(0x2A63);
    switch (t) {
    case ST(HEART_RATE): return &hr.uuid;
    case ST(SPEED_CADENCE): case ST(SPEED): case ST(CADENCE): return &csc.uuid;
    case ST(POWER): return &cp.uuid;
    case ST(RADAR): return &varia_chr.uuid;
    default: return NULL;
    }
}

/* ---- scanning ---- */

struct adv { openride_link_SensorType type; char name[30]; };

static bool ad_field(struct bt_data *d, void *user)
{
    struct adv *a = user;
    switch (d->type) {
    case BT_DATA_UUID16_SOME: case BT_DATA_UUID16_ALL:
        for (int i = 0; i + 1 < d->data_len; i += 2) {
            uint16_t u = (uint16_t)(d->data[i] | d->data[i + 1] << 8);
            if (u == BT_UUID_HRS_VAL) a->type = ST(HEART_RATE);
            else if (u == BT_UUID_CPS_VAL) a->type = ST(POWER);
            else if (u == BT_UUID_CSC_VAL && a->type == openride_link_SensorType_SENSOR_TYPE_UNSPECIFIED) a->type = ST(SPEED_CADENCE);
        }
        break;
    case BT_DATA_UUID128_SOME: case BT_DATA_UUID128_ALL:
        for (int i = 0; i + 16 <= d->data_len; i += 16)
            if (!memcmp(d->data + i, varia_svc.val, 16)) a->type = ST(RADAR);
        break;
    case BT_DATA_NAME_COMPLETE: case BT_DATA_NAME_SHORTENED: {
        size_t n = MIN(d->data_len, sizeof a->name - 1);
        memcpy(a->name, d->data, n);
        a->name[n] = 0;
        break;
    }
    default:
        break;
    }
    return true;
}

static void on_adv(const bt_addr_le_t *addr, int8_t rssi, uint8_t type, struct net_buf_simple *ad)
{
    struct adv a = { 0 };
    bt_data_parse(ad, ad_field, &a);
    if (a.type == openride_link_SensorType_SENSOR_TYPE_UNSPECIFIED && !a.name[0]) return;   /* nothing we use */
    port_ev_t p = { .kind = EV_BLE_ADV };
    memcpy(p.u.adv.addr, addr->a.val, 6);
    p.u.adv.random = addr->type != BT_ADDR_LE_PUBLIC;
    p.u.adv.rssi = rssi;
    p.u.adv.type = (uint8_t)a.type;
    memcpy(p.u.adv.name, a.name, sizeof a.name);
    port_post(&p);
}

bool ble_port_scan(void *ctx, bool on)
{
    if (!on) return !bt_le_scan_stop();
    struct bt_le_scan_param sp = { .type = BT_LE_SCAN_TYPE_ACTIVE, .options = BT_LE_SCAN_OPT_FILTER_DUPLICATE,
                                   .interval = BT_GAP_SCAN_FAST_INTERVAL, .window = BT_GAP_SCAN_FAST_WINDOW };
    return !bt_le_scan_start(&sp, on_adv);
}

/* ---- connections ---- */

static uint8_t on_notify(struct bt_conn *c, struct bt_gatt_subscribe_params *sp, const void *data, uint16_t len)
{
    link_t *l = CONTAINER_OF(sp, link_t, sub);
    if (!data) return BT_GATT_ITER_STOP;          /* unsubscribed */
    port_ev_t p = { .kind = EV_BLE_DATA };
    memcpy(p.u.data.addr, l->addr.a.val, 6);
    p.u.data.n = (uint8_t)MIN(len, PORT_BLE_DATA);
    memcpy(p.u.data.d, data, p.u.data.n);
    port_post(&p);
    return BT_GATT_ITER_CONTINUE;
}

static void on_subscribed(struct bt_conn *c, uint8_t err, struct bt_gatt_subscribe_params *sp)
{
    link_t *l = CONTAINER_OF(sp, link_t, sub);
    if (err) { bt_conn_disconnect(c, BT_HCI_ERR_REMOTE_USER_TERM_CONN); return; }   /* down follows */
    post_up(l, true);
}

static uint8_t on_discover(struct bt_conn *c, const struct bt_gatt_attr *attr, struct bt_gatt_discover_params *dp)
{
    link_t *l = CONTAINER_OF(dp, link_t, disc);
    if (!attr) { bt_conn_disconnect(c, BT_HCI_ERR_REMOTE_USER_TERM_CONN); return BT_GATT_ITER_STOP; }   /* not there */
    const struct bt_gatt_chrc *chrc = attr->user_data;
    l->sub = (struct bt_gatt_subscribe_params){ .notify = on_notify, .subscribe = on_subscribed,
                                                .value_handle = chrc->value_handle, .ccc_handle = 0,
                                                .end_handle = BT_ATT_LAST_ATTRIBUTE_HANDLE, .disc_params = &l->ccc_disc,
                                                .value = BT_GATT_CCC_NOTIFY };
    if (bt_gatt_subscribe(c, &l->sub)) bt_conn_disconnect(c, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
    return BT_GATT_ITER_STOP;
}

static void on_connected(struct bt_conn *c, uint8_t err)
{
    link_t *l = by_conn(c);
    if (!l) return;
    if (err) {                                     /* failed or cancelled; disconnected is not called */
        bt_conn_unref(l->conn);
        l->used = false;
        post_up(l, false);
        return;
    }
    l->disc = (struct bt_gatt_discover_params){ .uuid = chr_uuid(l->type), .func = on_discover,
                                                .start_handle = BT_ATT_FIRST_ATTRIBUTE_HANDLE,
                                                .end_handle = BT_ATT_LAST_ATTRIBUTE_HANDLE,
                                                .type = BT_GATT_DISCOVER_CHARACTERISTIC };
    if (!l->disc.uuid || bt_gatt_discover(c, &l->disc)) bt_conn_disconnect(c, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
}

static void on_disconnected(struct bt_conn *c, uint8_t reason)
{
    link_t *l = by_conn(c);
    if (!l) return;
    port_ev_t p = { .kind = EV_BLE_DOWN };
    memcpy(p.u.up.addr, l->addr.a.val, 6);
    bt_conn_unref(l->conn);
    l->used = false;
    port_post(&p);
}

BT_CONN_CB_DEFINE(hub_conn_cb) = { .connected = on_connected, .disconnected = on_disconnected };

bool ble_port_connect(void *ctx, const uint8_t a[6], bool random, openride_link_SensorType type)
{
    link_t *l = NULL;
    for (int i = 0; i < CONFIG_BT_MAX_CONN && !l; i++)
        if (!links[i].used) l = &links[i];
    if (!l || !chr_uuid(type)) return false;
    *l = (link_t){ .used = true, .type = type };
    l->addr.type = random ? BT_ADDR_LE_RANDOM : BT_ADDR_LE_PUBLIC;
    memcpy(l->addr.a.val, a, 6);
    if (bt_conn_le_create(&l->addr, BT_CONN_LE_CREATE_CONN, BT_LE_CONN_PARAM_DEFAULT, &l->conn)) {
        l->used = false;
        return false;
    }
    return true;
}

void ble_port_disconnect(void *ctx, const uint8_t a[6])
{
    link_t *l = by_addr(a);
    if (l) bt_conn_disconnect(l->conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);   /* also cancels a pending connect */
}

bool ble_port_init(void) { return !bt_enable(NULL); }

void ble_port_event(const port_ev_t *p)
{
    uint32_t now = port_now();
    switch (p->kind) {
    case EV_BLE_ADV:
        hub_ble_adv(&port_hub, p->u.adv.addr, p->u.adv.random, p->u.adv.rssi, (openride_link_SensorType)p->u.adv.type,
                    p->u.adv.name, now);
        break;
    case EV_BLE_UP: hub_ble_up(&port_hub, p->u.up.addr, p->u.up.ok, now); break;
    case EV_BLE_DOWN: hub_ble_down(&port_hub, p->u.up.addr, now); break;
    case EV_BLE_DATA: hub_ble_data(&port_hub, p->u.data.addr, p->u.data.d, p->u.data.n, now); break;
    default: break;
    }
}
