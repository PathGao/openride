/* hub thread (FIRMWARE §3.2, docs/SENSOR-HUB.md): the UART link to the nRF54L sensor hub. Bytes go through
 * hub_client into core/hubctl, which keeps the pairing list (the only copy) and sends key and list after every hub
 * reset; readings, radar views and links go on to the sensors thread, the per-kind link bits to ble for the status bar.
 * The hub is on whenever the board has one: sensors connect before a ride starts.
 *
 * The hub is supervised by core/copro (R1): with no sensor connected it is quiet, so it is pinged with GetInfo; a silent
 * hub is reset, then power-cycled, then given up on and reported to the UI.
 *
 * The ANT+ network key is not in the repository: OPENRIDE_ANT_KEY ("0x.., 0x.., ...", 8 bytes) comes from a local file
 * at build time (project/SConscript) and goes to the hub at run time. Without it the hub runs BLE only. */
#include <string.h>
#include "svc.h"
#include "hal_ble.h"
#include "hal_hub.h"
#include "hubctl.h"
#include "copro.h"
#include "selftest.h"

#ifdef OPENRIDE_ANT_KEY
static const uint8_t key[8] = { OPENRIDE_ANT_KEY };
#define KEY key
#else
#define KEY NULL
#endif

static void on_rx(uint32_t session, const uint8_t *b, size_t n)
{
    uint8_t d[4 + 64];
    if (n > 64) n = 64;
    memcpy(d, &session, 4);
    memcpy(d + 4, b, n);
    svc_post(SVC_HUB, MSG_HUB_BYTES, d, 4 + n);
}

static hubctl_t h;

static void io_write(void *ctx, const uint8_t *b, size_t n) { hal_hub_write(b, n); }

/* The kind bits of svc_link_view_t (hal_ble.h); radar has none, the radar view says connected. */
static int kind(openride_link_SensorType t)
{
    switch (t) {
    case openride_link_SensorType_SENSOR_HEART_RATE: return HAL_SENS_HR;
    case openride_link_SensorType_SENSOR_POWER: return HAL_SENS_POWER;
    case openride_link_SensorType_SENSOR_SPEED_CADENCE: case openride_link_SensorType_SENSOR_SPEED:
    case openride_link_SensorType_SENSOR_CADENCE: return HAL_SENS_CSC;
    default: return -1;
    }
}

static void publish_links(void)
{
    static uint8_t was[2] = { 0xFF, 0xFF };
    uint8_t d[2] = { 0, 0 };
    for (int i = 0; i < h.n; i++) {
        int k = kind(h.list[i].type);
        if (k < 0) continue;
        d[1] |= 1u << k;
        if (h.up[i]) d[0] |= 1u << k;
    }
    if (memcmp(d, was, 2) && svc_post(SVC_BLE, MSG_HUB_LINKS, d, 2)) memcpy(was, d, 2);
}

static void io_link(void *ctx, const sens_id_t *id, bool up)
{
    if (!up) svc_post(SVC_SENSORS, MSG_SENSOR_DOWN, id, sizeof *id);
}

static const hubctl_io_t io = { NULL, io_write, io_link };

/* Readings and radar views go straight to sensors; the rest is hubctl's. */
static void on_ev(void *ctx, const hub_ev_t *e)
{
    uint8_t d[sizeof(sens_id_t) + sizeof(radar_snap_t)];
    switch (e->kind) {
    case HUB_EV_READING:
        memcpy(d, &e->sensor.id, sizeof(sens_id_t));
        memcpy(d + sizeof(sens_id_t), &e->u.reading.r, sizeof(antp_reading_t));
        svc_post(SVC_SENSORS, MSG_SENSOR_READING, d, sizeof(sens_id_t) + sizeof(antp_reading_t));
        return;
    case HUB_EV_RADAR:
        memcpy(d, &e->sensor.id, sizeof(sens_id_t));
        memcpy(d + sizeof(sens_id_t), &e->u.radar.snap, sizeof(radar_snap_t));
        svc_post(SVC_SENSORS, MSG_SENSOR_RADAR, d, sizeof d);
        return;
    case HUB_EV_INFO:
        if (!e->u.info.compatible)
            rt_kprintf("hub: protocol %u..%u, ours %u: not used\n", (unsigned)e->u.info.min_proto_version,
                       (unsigned)e->u.info.proto_version, HUB_PROTO_VERSION);
        else if (e->u.info.boot)
            rt_kprintf("hub: started, %s %s, reset reason %d, ANT %d\n", e->u.info.soc, e->u.info.fw_version,
                       (int)e->u.info.reset_reason, e->u.info.ant_available);
        break;
    case HUB_EV_FAULT:
        rt_kprintf("hub: fault %d (%d)\n", (int)e->u.fault.code, (int)e->u.fault.detail);
        break;
    default:
        break;
    }
    hubctl_event(&h, e, rt_tick_get_millisecond(), &io);
}

void svc_hub(void *arg)
{
    static copro_t cp;
    static hub_client_t cl;
    copro_init(&cp, &copro_hub_cfg);
    hubctl_init(&h, KEY);
    hub_client_init(&cl);
    bool have = hal_hub_open(on_rx), on = false;
    uint32_t failed = 0, session = 1, rx_session = 0, last = 0;
    hal_hub_session(session);
    svc_msg_t m;
    for (;;) {
        if (svc_recv(SVC_HUB, &m, 250) && m.type == MSG_HUB_BYTES && m.len >= 4) {
            uint32_t s;
            memcpy(&s, m.data, 4);
            if (s == session) {                                     /* bytes from before the last reset: dropped */
                if (s != rx_session) { hub_client_init(&cl); rx_session = s; }   /* no frame spans a reset */
                copro_alive(&cp, rt_tick_get_millisecond());
                hub_client_feed(&cl, m.data + 4, m.len - 4u, on_ev, NULL);
            }
        }
        uint32_t now = rt_tick_get_millisecond();
        if (now - last < 250) { publish_links(); continue; }   /* readings arrive every few ms: they must not starve this */
        last = now;
        copro_want(&cp, have, now);
        copro_tick(&cp, now);
        bool want = copro_power(&cp) && !copro_in_reset(&cp);     /* a reset or power cycle starts the hub over */
        if (want != on) {
            on = want;
            if (!on) { hubctl_reset(&h, &io); hal_hub_session(++session); }
            hal_hub_reset(copro_in_reset(&cp));
            hal_hub_power(copro_power(&cp));
        }
        if (on && copro_probe_due(&cp, now)) hubctl_probe(&h, &io);
        if (cp.failed != failed) {
            failed = cp.failed;
            uint8_t b = 1u << ST_ANT;
            svc_post(SVC_UI, MSG_SELFTEST, &b, 1);
        }
        if (on) hubctl_tick(&h, now, &io);
        publish_links();
    }
}
