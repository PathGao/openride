/* ant thread (FIRMWARE §3.2, research/ant-plus.md 5.1): the D52M driver (core/ant.c) between hal_ant and the
 * sensors thread. On while a ride is recorded (§12 power policy), off otherwise. Until pairing records exist each
 * first-batch profile gets one wildcard channel that tracks the first device it finds.
 *
 * The module is supervised by core/copro (R1): ANT is quiet with no channel open, so it is pinged with a request for its
 * capabilities; a silent module is reset, then power-cycled, and the driver starts over each time; given up, it is
 * reported to the UI and BLE sensors carry on.
 *
 * The ANT+ network key is not in the repository: OPENRIDE_ANT_KEY ("0x.., 0x.., ...", 8 bytes) comes from a local
 * file at build time (project/SConscript). Without it the driver stays in ANT_NO_KEY and ANT+ is off. */
#include <string.h>
#include "svc.h"
#include "ant.h"
#include "antp.h"
#include "hal_ant.h"
#include "sensors.h"
#include "copro.h"
#include "selftest.h"

#ifdef OPENRIDE_ANT_KEY
static const uint8_t key[8] = { OPENRIDE_ANT_KEY };
#define KEY key
#else
#define KEY NULL
#endif

static const uint8_t types[] = { ANTP_POWER, ANTP_SPEED_CADENCE, ANTP_HR, ANTP_RADAR, ANTP_SPEED, ANTP_CADENCE };

static void on_rx(uint32_t session, const uint8_t *b, size_t n)
{
    uint8_t d[4 + 64];
    if (n > 64) n = 64;
    memcpy(d, &session, 4);
    memcpy(d + 4, b, n);
    svc_post(SVC_ANT, MSG_ANT_BYTES, d, 4 + n);
}

static ant_t a;

static void flush(const ant_out_t *o)
{
    hal_ant_session(a.session);
    for (int i = 0; i < o->n_tx; i++) {
        uint8_t b[ANT_MAX_DATA + 4];
        size_t n = ant_msg_encode(&o->tx[i], b, sizeof b);
        if (n) hal_ant_write(b, n);
    }
    if (o->data) {
        const ant_ch_t *c = &a.ch[o->data_ch];
        ant_id_t id = o->data_id.num ? o->data_id : c->got;
        uint8_t d[sizeof(sens_id_t) + 8];
        sens_id_t sid = sens_ant_id(id.num, c->want.type, id.trans);
        memcpy(d, &sid, sizeof sid);
        memcpy(d + sizeof sid, o->page, 8);
        if (id.num) svc_post(SVC_SENSORS, MSG_ANT_PAGE, d, sizeof d);
    }
}

void svc_ant(void *arg)
{
    static copro_t cp;
    copro_init(&cp, &copro_ant_cfg);
    ant_init(&a, KEY);
    bool have = hal_ant_open(on_rx), on = false;
    uint32_t failed = 0;
    ant_rx_t rx = { 0 };
    uint32_t rx_session = 0, last = 0;
    ant_out_t o;
    svc_msg_t m;
    for (;;) {
        if (svc_recv(SVC_ANT, &m, 250) && m.type == MSG_ANT_BYTES) {
            uint32_t s;
            memcpy(&s, m.data, 4);
            if (s != rx_session) { rx = (ant_rx_t){ 0 }; rx_session = s; }   /* no frame spans a reset */
            copro_alive(&cp, rt_tick_get_millisecond());
            for (int i = 4; i < m.len; i++)
                if (ant_rx_byte(&rx, m.data[i])) { ant_rx(&a, s, &rx.m, rt_tick_get_millisecond(), &o); flush(&o); }
        }
        uint32_t now = rt_tick_get_millisecond();
        if (now - last < 250) continue;                /* broadcasts arrive every few ms: they must not starve this */
        last = now;
        rec_state_t rs;
        snap_read(&svc_snap_rec, &rs, sizeof rs);
        copro_want(&cp, have && rs != REC_IDLE && rs != REC_SAVING, now);
        copro_tick(&cp, now);
        bool want = copro_power(&cp) && !copro_in_reset(&cp);       /* a reset or power cycle restarts the driver */
        if (want != on) {
            on = want;
            if (!on) ant_power(&a, false, now, &o), flush(&o);
            hal_ant_reset(copro_in_reset(&cp));
            hal_ant_power(copro_power(&cp));
            if (on) ant_power(&a, true, now, &o), flush(&o);
        }
        if (copro_probe_due(&cp, now)) {                            /* request message 0x4D: capabilities 0x54 */
            ant_msg_t q = { 0x4D, 2, { 0, 0x54 } };
            uint8_t b[ANT_MAX_DATA + 4];
            size_t n = ant_msg_encode(&q, b, sizeof b);
            if (n) hal_ant_write(b, n);
        }
        if (cp.failed != failed) {
            failed = cp.failed;
            uint8_t b = 1u << ST_ANT;
            svc_post(SVC_UI, MSG_SELFTEST, &b, 1);
        }
        ant_tick(&a, now, &o);
        flush(&o);
        for (uint8_t ch = 0; on && ch < sizeof types; ch++)     /* reopen after a search timeout */
            if (a.ch[ch].st == ANT_CH_CLOSED && ant_open(&a, ch, (ant_id_t){ 0, types[ch], 0 }, antp_period(types[ch]), now, &o))
                flush(&o);
    }
}
