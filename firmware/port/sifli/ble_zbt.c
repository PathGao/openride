/* hal_ble on the Zephyr host stack shipped with the SDK (ZBT, FIRMWARE §8.2 Q1).
 * Peripheral: one openride service with RX (write, write without response) and TX (notify), both needing an
 * encrypted and authenticated link (PROTOCOL §2, §3); LE Secure Connections with numeric comparison, new bonds only
 * while the 配对手机 menu is open. Central: heart rate, cycling speed/cadence and cycling power sensors, one of
 * each, subscribed to their measurement characteristic (FIRMWARE §8.1). The central is always compiled but only started
 * with OPENRIDE_BLE_SENSORS_57X; by default the sensor hub connects BLE sensors. Compiled only; not tried on the board (W4).
 * Not written yet: sensor pairing records and reconnect backoff, Device Information and Battery services,
 * a second phone getting DeviceHello{BUSY} before the disconnect. */
#include <rtthread.h>
#include <string.h>
#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/byteorder.h>
#include "hal_ble.h"

/* 4f52xxxx-c367-439f-af2a-d3a7fb4d538b (PROTOCOL §3) */
#define OR_UUID(x) BT_UUID_128_ENCODE(0x4f520000 | (x), 0xc367, 0x439f, 0xaf2a, 0xd3a7fb4d538bULL)
static struct bt_uuid_128 svc_uuid = BT_UUID_INIT_128(OR_UUID(1));
static struct bt_uuid_128 rx_uuid = BT_UUID_INIT_128(OR_UUID(2));
static struct bt_uuid_128 tx_uuid = BT_UUID_INIT_128(OR_UUID(3));

static const hal_ble_cb_t *cb;
static struct bt_conn *phone;
static bool tx_on, pairing_open;
static struct bt_conn *confirm_conn;

/* ---- peripheral ---- */

/* Called on security, CCC and MTU changes, in any order; reports only what changed. */
static void phone_state(void)
{
    static bool last_up;
    static uint16_t last_mtu;
    bool up = phone && tx_on && bt_conn_get_security(phone) >= BT_SECURITY_L4;
    uint16_t mtu = up ? bt_gatt_get_mtu(phone) : 0;
    if (up == last_up && mtu == last_mtu) return;
    last_up = up;
    last_mtu = mtu;
    if (cb->phone_link) cb->phone_link(up, mtu);
}

static void mtu_updated(struct bt_conn *conn, uint16_t tx, uint16_t rx)
{
    if (conn == phone) phone_state();
}
static struct bt_gatt_cb gatt_cb = { .att_mtu_updated = mtu_updated };

static ssize_t rx_write(struct bt_conn *conn, const struct bt_gatt_attr *attr, const void *buf, uint16_t len,
                        uint16_t offset, uint8_t flags)
{
    if (conn == phone && cb->phone_rx) cb->phone_rx(buf, len);
    return len;
}

static void tx_ccc(const struct bt_gatt_attr *attr, uint16_t value)
{
    tx_on = value == BT_GATT_CCC_NOTIFY;
    phone_state();
}

BT_GATT_SERVICE_DEFINE(openride_svc,
    BT_GATT_PRIMARY_SERVICE(&svc_uuid),
    BT_GATT_CHARACTERISTIC(&rx_uuid.uuid, BT_GATT_CHRC_WRITE | BT_GATT_CHRC_WRITE_WITHOUT_RESP,
                           BT_GATT_PERM_WRITE_AUTHEN, NULL, rx_write, NULL),
    BT_GATT_CHARACTERISTIC(&tx_uuid.uuid, BT_GATT_CHRC_NOTIFY, BT_GATT_PERM_NONE, NULL, NULL, NULL),
    BT_GATT_CCC(tx_ccc, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE_AUTHEN),
);

static const struct bt_data ad[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
    BT_DATA_BYTES(BT_DATA_UUID128_ALL, OR_UUID(1)),
};
static char adv_name[24];
static struct bt_data sd[1];

static void advertise(struct k_work *w)
{
    int err = bt_le_adv_start(BT_LE_ADV_CONN_FAST_1, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));
    if (err && err != -EALREADY) rt_kprintf("ble: advertising failed %d\n", err);
}
static K_WORK_DEFINE(adv_work, advertise);

int hal_ble_notify(const uint8_t *b, size_t n)
{
    if (!phone || !tx_on) return -ENOTCONN;
    return bt_gatt_notify(phone, &openride_svc.attrs[4], b, (uint16_t)n);   /* service, RX decl, RX, TX decl, TX value */
}

/* Numeric comparison: the six digits go to the UI, the user answers with hal_ble_passkey_confirm. */
static void passkey_confirm(struct bt_conn *conn, unsigned int passkey)
{
    if (!pairing_open) {
        bt_conn_auth_cancel(conn);
        return;
    }
    confirm_conn = conn;
    rt_kprintf("ble: passkey %06u\n", passkey);
    if (cb->passkey) cb->passkey(passkey);
}

/* Without a display callback the host declares NoInputNoOutput and L4 fails with AUTH_REQUIREMENT (DevKit
 * 2026-12-03). Only a keyboard-only phone gets here: it types the digits, nothing to confirm. */
static void passkey_display(struct bt_conn *conn, unsigned int passkey)
{
    if (!pairing_open) {
        bt_conn_auth_cancel(conn);
        return;
    }
    rt_kprintf("ble: passkey %06u (type it on the phone)\n", passkey);
    if (cb->passkey) cb->passkey(passkey);
}

static void auth_cancel(struct bt_conn *conn) { confirm_conn = NULL; }

static struct bt_conn_auth_cb auth_cb = {
    .passkey_display = passkey_display,
    .passkey_confirm = passkey_confirm,
    .cancel = auth_cancel,
};

void hal_ble_pairing_open(bool open) { pairing_open = open; }

/* DevKit test (DEVKIT-TEST T5): the pairing screen and its confirm key are not written, so the shell stands in.
 * `ble_pair` opens the window; the phone's six digits are logged; `ble_confirm 1` (or 0) answers. */
static int ble_pair(int argc, char **argv)
{
    hal_ble_pairing_open(argc < 2 || argv[1][0] != '0');
    rt_kprintf("ble: pairing window %s\n", pairing_open ? "open" : "closed");
    return 0;
}
MSH_CMD_EXPORT(ble_pair, open the phone pairing window: ble_pair [0]);
static int ble_confirm(int argc, char **argv)
{
    hal_ble_passkey_confirm(argc < 2 || argv[1][0] != '0');
    return 0;
}
MSH_CMD_EXPORT(ble_confirm, answer the numeric comparison: ble_confirm [0]);

void hal_ble_passkey_confirm(bool ok)
{
    struct bt_conn *c = confirm_conn;
    confirm_conn = NULL;
    if (!c) return;
    if (ok) bt_conn_auth_passkey_confirm(c);
    else bt_conn_auth_cancel(c);
}

/* ---- central ---- */

typedef struct {
    struct bt_conn *conn;
    struct bt_uuid_16 uuid;
    struct bt_gatt_discover_params disc;
    struct bt_gatt_subscribe_params sub;
} sens_t;

static sens_t sens[HAL_SENS_KINDS];
static bool scanning;
static const uint16_t svc16[HAL_SENS_KINDS] = { 0x180D, 0x1816, 0x1818 };
static const uint16_t chr16[HAL_SENS_KINDS] = { 0x2A37, 0x2A5B, 0x2A63 };

static int kind_of(struct bt_conn *c)
{
    for (int k = 0; k < HAL_SENS_KINDS; k++)
        if (sens[k].conn == c) return k;
    return -1;
}

static uint8_t on_notify(struct bt_conn *conn, struct bt_gatt_subscribe_params *p, const void *data, uint16_t len)
{
    int k = kind_of(conn);
    if (!data) {
        p->value_handle = 0;
        return BT_GATT_ITER_STOP;
    }
    if (k >= 0 && cb->sensor_rx) cb->sensor_rx((hal_sens_kind_t)k, data, len);
    return BT_GATT_ITER_CONTINUE;
}

/* Service -> measurement characteristic -> its CCC -> subscribe. */
static uint8_t on_discover(struct bt_conn *conn, const struct bt_gatt_attr *attr, struct bt_gatt_discover_params *d)
{
    int k = kind_of(conn);
    if (k < 0 || !attr) return BT_GATT_ITER_STOP;
    sens_t *s = &sens[k];
    if (d->type == BT_GATT_DISCOVER_PRIMARY) {
        s->uuid = (struct bt_uuid_16)BT_UUID_INIT_16(chr16[k]);
        d->type = BT_GATT_DISCOVER_CHARACTERISTIC;
    } else if (d->type == BT_GATT_DISCOVER_CHARACTERISTIC) {
        s->sub.value_handle = bt_gatt_attr_value_handle(attr);
        s->uuid = (struct bt_uuid_16)BT_UUID_INIT_16(BT_UUID_GATT_CCC_VAL);
        d->type = BT_GATT_DISCOVER_DESCRIPTOR;
    } else {
        s->sub.notify = on_notify;
        s->sub.value = BT_GATT_CCC_NOTIFY;
        s->sub.ccc_handle = attr->handle;
        bt_gatt_subscribe(conn, &s->sub);
        if (cb->sensor_link) cb->sensor_link((hal_sens_kind_t)k, true);
        return BT_GATT_ITER_STOP;
    }
    d->uuid = &s->uuid.uuid;
    d->start_handle = attr->handle + 1;
    bt_gatt_discover(conn, d);
    return BT_GATT_ITER_STOP;
}

static void start_scan(void);

static bool ad_uuid(struct bt_data *data, void *user)
{
    int *kind = user;
    if (data->type != BT_DATA_UUID16_SOME && data->type != BT_DATA_UUID16_ALL) return true;
    for (int i = 0; i + 1 < data->data_len; i += 2) {
        uint16_t u = sys_get_le16(&data->data[i]);
        for (int k = 0; k < HAL_SENS_KINDS; k++)
            if (u == svc16[k] && !sens[k].conn) { *kind = k; return false; }
    }
    return true;
}

static void device_found(const bt_addr_le_t *addr, int8_t rssi, uint8_t type, struct net_buf_simple *ad_buf)
{
    if (type != BT_GAP_ADV_TYPE_ADV_IND && type != BT_GAP_ADV_TYPE_ADV_DIRECT_IND) return;
    int k = -1;
    bt_data_parse(ad_buf, ad_uuid, &k);
    if (k < 0 || bt_le_scan_stop()) return;
    scanning = false;
    if (bt_conn_le_create(addr, BT_CONN_LE_CREATE_CONN, BT_LE_CONN_PARAM_DEFAULT, &sens[k].conn)) {
        sens[k].conn = NULL;
        start_scan();
    }
}

static void start_scan(void)
{
    if (scanning) return;
    bool missing = false;
    for (int k = 0; k < HAL_SENS_KINDS; k++) missing |= !sens[k].conn;
    if (missing && !bt_le_scan_start(BT_LE_SCAN_PASSIVE, device_found)) scanning = true;
}

void hal_ble_scan_sensors(bool on)
{
    if (on) start_scan();
    else if (scanning && !bt_le_scan_stop()) scanning = false;
}

/* ---- connections ---- */

static void connected(struct bt_conn *conn, uint8_t err)
{
    int k = kind_of(conn);
    if (k >= 0) {
        if (err) {
            bt_conn_unref(sens[k].conn);
            sens[k].conn = NULL;
        } else {
            sens_t *s = &sens[k];
            s->uuid = (struct bt_uuid_16)BT_UUID_INIT_16(svc16[k]);
            memset(&s->disc, 0, sizeof s->disc);
            s->disc.uuid = &s->uuid.uuid;
            s->disc.func = on_discover;
            s->disc.start_handle = BT_ATT_FIRST_ATTRIBUTE_HANDLE;
            s->disc.end_handle = BT_ATT_LAST_ATTRIBUTE_HANDLE;
            s->disc.type = BT_GATT_DISCOVER_PRIMARY;
            bt_gatt_discover(conn, &s->disc);
        }
        start_scan();
        return;
    }
    rt_kprintf("ble: phone connected, err %u\n", err);
    if (err) return;
    if (phone) {                       /* v1 takes one phone (PROTOCOL §2) */
        bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
        return;
    }
    phone = bt_conn_ref(conn);
    tx_on = false;
    bt_conn_set_security(conn, BT_SECURITY_L4);
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
    int k = kind_of(conn);
    if (k >= 0) {
        bt_conn_unref(sens[k].conn);
        sens[k].conn = NULL;
        if (cb->sensor_link) cb->sensor_link((hal_sens_kind_t)k, false);
        start_scan();
        return;
    }
    if (conn == confirm_conn) confirm_conn = NULL;   /* the host calls .cancel only on Pairing Failed, not on a drop */
    if (conn != phone) return;
    rt_kprintf("ble: phone disconnected, reason 0x%02x\n", reason);
    bt_conn_unref(phone);
    phone = NULL;
    tx_on = false;
    phone_state();
    k_work_submit(&adv_work);
}

static void security_changed(struct bt_conn *conn, bt_security_t level, enum bt_security_err err)
{
    if (conn != phone) return;
    rt_kprintf("ble: phone security level %d, err %d\n", level, err);
    phone_state();
}

BT_CONN_CB_DEFINE(conn_cb) = {
    .connected = connected,
    .disconnected = disconnected,
    .security_changed = security_changed,
};

int hal_ble_init(const hal_ble_cb_t *c, const char *name)
{
    cb = c;
    rt_strncpy(adv_name, name, sizeof adv_name - 1);
    sd[0] = (struct bt_data)BT_DATA(BT_DATA_NAME_COMPLETE, adv_name, (uint8_t)strlen(adv_name));
    int err = bt_enable(NULL);
    if (err) return err;
    /* Bonds live in the SDK's KVDB_BLE (NVDS) partition; without this a reboot forgets the phone and it cannot
     * reconnect until it is unpaired on the phone too (DevKit 2026-12-03). */
    err = settings_load();
    if (err) rt_kprintf("ble: bonds not loaded %d\n", err);
    bt_conn_auth_cb_register(&auth_cb);
    bt_gatt_cb_register(&gatt_cb);
    advertise(NULL);
    return 0;
}
