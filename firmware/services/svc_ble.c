/* ble thread (FIRMWARE §3.2, §6, §8): turns hal_ble callbacks into messages, reassembles fragments, decodes
 * PhoneMsg, drains the three send queues, and hands sensor notifications of its own central (OPENRIDE_BLE_SENSORS_57X)
 * to the sensors thread. The session state machine of
 * PROTOCOL §10.3 is not written yet; of the phone's messages LiveSubscribe (ride events, radar) and VoiceClip are handled,
 * the rest are only logged. Also: RideEvent numbering and sending (PROTOCOL §13.14; the accessory GATT client is not
 * written, only the phone gets them) and DeviceStatus when a field changes (§13.2). */
#include <string.h>
#include "svc.h"
#include "fusion.h"
#include "frag.h"
#include "link.h"
#include "txq.h"
#include "status.h"
#include "hal_ble.h"

static void cb_phone_link(bool up, uint16_t mtu)
{
    uint8_t d[3] = { up, (uint8_t)mtu, (uint8_t)(mtu >> 8) };
    svc_post(SVC_BLE, MSG_PHONE_LINK, d, sizeof d);
}
static void cb_phone_rx(const uint8_t *b, size_t n) { svc_post(SVC_BLE, MSG_PHONE_RX, b, n); }
static void cb_passkey(uint32_t k) { svc_post(SVC_UI, MSG_PASSKEY, &k, sizeof k); }
static void cb_sensor_link(hal_sens_kind_t k, bool up) { uint8_t d[2] = { (uint8_t)k, up }; svc_post(SVC_BLE, MSG_SENSOR_LINK, d, 2); }
static void cb_sensor_rx(hal_sens_kind_t k, const uint8_t *b, size_t n)
{
    uint8_t d[64];
    if (n + 1 > sizeof d) return;
    d[0] = (uint8_t)k;
    memcpy(d + 1, b, n);
    svc_post(SVC_BLE, MSG_SENSOR_RX, d, n + 1);
}
static const hal_ble_cb_t cbs = { cb_phone_link, cb_phone_rx, cb_passkey, cb_sensor_link, cb_sensor_rx };

static svc_link_view_t link_view;
static uint8_t own_up, own_paired, hub_up, hub_listed;    /* the 57X central's sensors and the hub's */

static void on_sensor_link(hal_sens_kind_t k, bool up)
{
    own_up = up ? own_up | 1u << k : own_up & ~(1u << k);
    if (up) own_paired |= 1u << k;
}

svc_voice_t svc_voice[2] __attribute__((section(".bss.l2_non_ret_bss_voice")));   /* 2 x 24 KB: PSRAM */
static int voice_cur;
static bool voice_handed;      /* the current slot holds a clip posted to audio */

static void on_voice(const openride_link_VoiceClip *c)
{
    if (c->seq == 0 && voice_handed) { voice_cur ^= 1; voice_handed = false; }
    svc_voice_t *s = &svc_voice[voice_cur];
    if (c->seq == 0) s->gen++;                                  /* audio drops a copy it was still making of this slot */
    voice_msg_t vm = { c->clip_id, c->seq, c->last, (uint8_t)c->codec, (uint8_t)c->purpose, c->duration_ms, c->data.bytes, c->data.size };
    if (voice_rx_feed(&s->rx, &vm) != VOICE_DONE) return;
    svc_voice_msg_t v = { (uint8_t)voice_cur, s->rx.codec, s->rx.purpose, s->gen, s->rx.n };
    svc_post(SVC_AUDIO, MSG_VOICE, &v, sizeof v);
    voice_handed = true;
}

static bool send(txq_t *q, const openride_link_DeviceMsg *msg)
{
    static uint8_t b[256];
    size_t n;
    return link_encode_device(msg, b, sizeof b, &n) && txq_push(q, TXQ_CONTROL, b, n) == 0;
}

static void send_events(txq_t *q, const openride_link_RideEvent *e, int n)
{
    for (int i = 0; i < n; i++) {
        openride_link_DeviceMsg msg = openride_link_DeviceMsg_init_zero;
        msg.which_body = openride_link_DeviceMsg_ride_event_tag;
        msg.body.ride_event = e[i];
        send(q, &msg);
    }
}

/* Numbered even with nobody listening: seq is one counter for every receiver. */
static void emit_events(txq_t *q, event_t *ev, const event_in_t *in, bool listening)
{
    openride_link_RideEvent o[EVENT_MAX_OUT];
    int k = event_update(ev, in, o);
    if (listening) send_events(q, o, k);
}

/* RadarData from the radar snapshot (PROTOCOL §13.7); the sensors thread says when it changed. */
static void send_radar(txq_t *q)
{
    radar_snap_t r;
    snap_pos_t pos;
    snap_read(&svc_snap_radar, &r, sizeof r);
    snap_read(&svc_snap_pos, &pos, sizeof pos);
    openride_link_DeviceMsg msg = openride_link_DeviceMsg_init_zero;
    msg.which_body = openride_link_DeviceMsg_radar_data_tag;
    radar_to_pb(&r, pos.utc_ms > 0 ? (uint64_t)pos.utc_ms : 0, &msg.body.radar_data);
    send(q, &msg);
}

/* DeviceHello in answer to Hello (PROTOCOL §10.1, §9): versions, the panel's size and the largest base map frame for
 * it (§13.4), the voice codec. The rest of the session state machine (§10.3) is not written. */
static void send_hello(txq_t *q, uint32_t req, const openride_link_Hello *h)
{
    svc_display_view_t dv;
    snap_read(&svc_snap_display, &dv, sizeof dv);
    openride_link_DeviceMsg msg = openride_link_DeviceMsg_init_zero;
    msg.req = req;
    msg.which_body = openride_link_DeviceMsg_device_hello_tag;
    openride_link_DeviceHello *d = &msg.body.device_hello;
    d->link_version = d->min_link_version = openride_link_LinkVersion_LINK_VERSION_1;
    strncpy(d->fw_version, "fw-v" OPENRIDE_FW_VERSION, sizeof d->fw_version - 1);
    d->max_message = FRAG_MAX_MESSAGE;
    link_hello_display(d, dv.w ? dv.w : 240, dv.w ? dv.h : 320);
    d->audio_codecs_count = 1;
    d->audio_codecs[0] = openride_link_AudioCodec_AUDIO_IMA_ADPCM;
    d->code = h->link_version < d->min_link_version ? openride_link_ResultCode_RESULT_INCOMPATIBLE : openride_link_ResultCode_RESULT_OK;
    send(q, &msg);
}

/* DeviceStatus from the snapshots, sent when a field changed (PROTOCOL §13.2). */
static void send_status(txq_t *q, status_t *st)
{
    svc_ui_view_t ui;
    svc_storage_view_t sto;
    svc_power_view_t pw;
    snap_pos_t pos;
    rec_state_t rs;
    snap_read(&svc_snap_ui, &ui, sizeof ui);
    snap_read(&svc_snap_storage, &sto, sizeof sto);
    snap_read(&svc_snap_power, &pw, sizeof pw);
    snap_read(&svc_snap_pos, &pos, sizeof pos);
    snap_read(&svc_snap_rec, &rs, sizeof rs);
    if (!pw.known) return;     /* no gauge (dev board): a battery of 0 % would mislead the phone more than silence */
    openride_link_DeviceStatus d = openride_link_DeviceStatus_init_zero;
    d.battery_percent = pw.pct;
    d.battery_mv = pw.mv;
    d.recording = (openride_link_RecordingState)rec_link_state(rs);
    d.storage = sto.state == STO_READY ? (sto.full ? openride_link_StorageState_STORAGE_FULL : openride_link_StorageState_STORAGE_OK)
              : sto.state == STO_DRAINING || sto.state == STO_EXPORTED || sto.state == STO_REMOUNTING ? openride_link_StorageState_STORAGE_USB_MODE
              : sto.state == STO_UNREADABLE ? openride_link_StorageState_STORAGE_UNREADABLE : openride_link_StorageState_STORAGE_NO_CARD;
    d.storage_free_bytes = (uint64_t)(sto.free_gb * 1073741824.0f);
    d.gnss_fix = fusion_gnss_fix(pos.state);
    d.map_visible = ui.map_visible;
    d.color_scheme_now = (openride_link_ColorScheme)ui.scheme_now;
    if (!status_changed(st, &d)) return;
    openride_link_DeviceMsg msg = openride_link_DeviceMsg_init_zero;
    msg.which_body = openride_link_DeviceMsg_device_status_tag;
    msg.body.device_status = d;
    if (!send(q, &msg)) st->have = false;                       /* queue full: try again next round */
}

void svc_ble(void *arg)
{
    static frag_rx_t rx;
    static __attribute__((section(".bss.l2_non_ret_bss_txq"))) txq_t txq;   /* 53 KB: PSRAM */
    static openride_link_PhoneMsg msg;
    static uint8_t frag[247];              /* taken from txq but not yet accepted by the stack */
    size_t frag_n = 0;
    uint16_t mtu = 23;
    bool up = false, ride_events = false, radar = false;
    static event_t ev;
    static event_in_t ride;
    static status_t status;
    event_init(&ev);
    voice_rx_reset(&svc_voice[0].rx);
    voice_rx_reset(&svc_voice[1].rx);
    frag_rx_reset(&rx);
    txq_init(&txq);
    int err = hal_ble_init(&cbs, "OpenRide");
    rt_kprintf("ble: init %d\n", err);
#ifdef OPENRIDE_BLE_SENSORS_57X
    hal_ble_scan_sensors(true);        /* BLE sensors are the 57X's; otherwise the sensor hub's (svc_hub.c) */
#endif
    svc_msg_t m;
    for (;;) {
        bool got = svc_recv(SVC_BLE, &m, up && (frag_n || !txq_idle(&txq)) ? 20 : -1);
        if (got) switch (m.type) {
        case MSG_PHONE_LINK:
            mtu = (uint16_t)(m.data[1] | m.data[2] << 8);
            if (up == (bool)m.data[0]) break;   /* the MTU grew on the same link: keep the session */
            up = m.data[0];
            frag_rx_reset(&rx);            /* per-connection state goes on connect and disconnect (PROTOCOL §10.4) */
            txq_init(&txq);
            frag_n = 0;
            link_view.phone_up = up;
            link_view.phone_paired |= up;
            ride_events = radar = false;   /* subscriptions are per connection (§10.4) */
            status.have = false;
            voice_rx_reset(&svc_voice[voice_cur].rx);
            break;
        case MSG_PHONE_RX: {
            const uint8_t *b;
            size_t n;
            if (frag_feed(&rx, m.data, m.len, &b, &n) == 1) {
                if (!link_decode_phone(b, n, &msg)) { rt_kprintf("ble: undecodable PhoneMsg, %u bytes\n", (unsigned)n); break; }
                if (msg.which_body == openride_link_PhoneMsg_voice_clip_tag) on_voice(&msg.body.voice_clip);
                else if (msg.which_body == openride_link_PhoneMsg_hello_tag) send_hello(&txq, msg.req, &msg.body.hello);
                else if (msg.which_body == openride_link_PhoneMsg_live_subscribe_tag) {
                    bool was = ride_events, was_radar = radar;
                    ride_events = radar = false;
                    for (pb_size_t i = 0; i < msg.body.live_subscribe.topics_count; i++) {
                        ride_events |= msg.body.live_subscribe.topics[i] == openride_link_LiveTopic_LIVE_TOPIC_RIDE_EVENTS;
                        radar |= msg.body.live_subscribe.topics[i] == openride_link_LiveTopic_LIVE_TOPIC_RADAR;
                    }
                    if (radar && !was_radar) send_radar(&txq);
                    if (ride_events && !was) {     /* a new receiver gets the current state first (§13.14) */
                        openride_link_RideEvent o[EVENT_MAX_OUT];
                        send_events(&txq, o, event_resync(&ev, o));
                    }
                } else rt_kprintf("ble: PhoneMsg body %u req %u\n", (unsigned)msg.which_body, (unsigned)msg.req);
            }
            break;
        }
        case MSG_SENSOR_LINK:
            on_sensor_link((hal_sens_kind_t)m.data[0], m.data[1]);
            svc_post(SVC_SENSORS, MSG_SENSOR_LINK, m.data, m.len);
            break;
        case MSG_SENSOR_RX: svc_post(SVC_SENSORS, MSG_SENSOR_RX, m.data, m.len); break;
        case MSG_HUB_LINKS:
            hub_up = m.data[0];
            hub_listed = m.data[1];
            break;
        case MSG_RIDE_STATE: {
            event_in_t in;
            memcpy(&in, m.data, sizeof in);
            in.brake = ride.brake; in.brake_level = ride.brake_level;   /* the brake is sens's share */
            ride = in;
            emit_events(&txq, &ev, &ride, up && ride_events);
            break;
        }
        case MSG_RADAR:
            if (up && radar) send_radar(&txq);
            break;
        case MSG_BRAKE:
            ride.brake = m.data[0];
            memcpy(&ride.brake_level, m.data + 1, 4);
            emit_events(&txq, &ev, &ride, up && ride_events);
            break;
        }
        if (up) send_status(&txq, &status);
        link_view.sensors_up = own_up | hub_up;
        link_view.sensors_paired = own_paired | hub_listed;
        snap_publish(&svc_snap_link, &link_view, sizeof link_view);
        while (up && (frag_n || txq_next_fragment(&txq, mtu, frag, &frag_n) == 1)) {
            if (hal_ble_notify(frag, frag_n)) break;   /* stack buffers full: retry the same fragment next round */
            frag_n = 0;
        }
    }
}
