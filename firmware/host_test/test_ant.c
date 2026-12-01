/* ANT serial messages, the D52M channel driver and the ANT+ page decoders.
 * Vectors: the channel response A4 03 40 00 46 00 A1 is openant's tests/base/test_message.py (MIT). The data pages
 * are built from the layouts in openant devices/power_meter.py, heart_rate.py, bike_speed_cadence.py (MIT) and StephenHidem/AntPlus BikeRadar.cs (MIT); no captured
 * ANT+ traffic was available. The network key here is a dummy, not the ANT+ key. */
#include <string.h>
#include "ant.h"
#include "antp.h"
#include "check.h"

static const uint8_t KEY[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };

static void framing(void)
{
    ant_msg_t m = { .id = ANT_ID_RESET, .len = 1, .d = { 0 } };
    uint8_t b[32];
    CHECK_EQ(ant_msg_encode(&m, b, sizeof b), 5);
    CHECK(!memcmp(b, "\xA4\x01\x4A\x00\xEF", 5));

    static const uint8_t openant[] = { 0xA4, 0x03, 0x40, 0x00, 0x46, 0x00, 0xA1 };
    ant_rx_t r = { 0 };
    int got = 0;
    for (size_t i = 0; i < sizeof openant; i++) got += ant_rx_byte(&r, openant[i]);
    CHECK_EQ(got, 1);
    CHECK(r.m.id == 0x40 && r.m.len == 3 && r.m.d[1] == 0x46 && r.m.d[2] == 0);

    /* noise, a bad checksum, then a good message: only the good one, the bad one counted */
    static const uint8_t mix[] = { 0x00, 0x13, 0xA4, 0x03, 0x40, 0x00, 0x46, 0x00, 0xA2, 0xA4, 0x03, 0x40, 0x00, 0x46, 0x00, 0xA1 };
    ant_rx_t r2 = { 0 };
    got = 0;
    for (size_t i = 0; i < sizeof mix; i++) got += ant_rx_byte(&r2, mix[i]);
    CHECK_EQ(got, 1);
    CHECK_EQ(r2.bad, 1);
    CHECK_EQ(ant_msg_encode(&m, b, 4), 0);
}

static ant_msg_t resp(uint8_t ch, uint8_t id, uint8_t code) { return (ant_msg_t){ ANT_ID_CHANNEL_EVENT, 3, { ch, id, code } }; }
static ant_msg_t startup(void) { return (ant_msg_t){ ANT_ID_STARTUP, 1, { 0 } }; }

/* Answer every command until nothing is in flight. Returns the ids of the commands answered, in order. */
static int answer_all(ant_t *a, ant_out_t *o, uint32_t now, uint8_t *ids)
{
    int n = 0;
    while (o->n_tx) {
        ant_msg_t c = o->tx[o->n_tx - 1];
        ids[n++] = c.id;
        ant_msg_t r = resp(c.d[0], c.id, ANT_OK);
        ant_rx(a, a->session, &r, now, o);
    }
    return n;
}

static void bring_up(ant_t *a, ant_out_t *o)
{
    ant_init(a, KEY);
    ant_power(a, true, 0, o);
    CHECK_EQ(o->n_tx, 1);
    CHECK_EQ(o->tx[0].id, ANT_ID_RESET);
    ant_msg_t s = startup();
    ant_rx(a, a->session, &s, 10, o);
    CHECK_EQ(o->tx[0].id, ANT_ID_NETWORK_KEY);
    CHECK(!memcmp(o->tx[0].d + 1, KEY, 8));
    uint8_t ids[16];
    CHECK_EQ(answer_all(a, o, 20, ids), 2);
    CHECK_EQ(a->st, ANT_READY);
}

static void open_and_track(void)
{
    ant_t a; ant_out_t o;
    bring_up(&a, &o);
    CHECK(ant_open(&a, 0, (ant_id_t){ 0, ANTP_HR, 0 }, antp_period(ANTP_HR), 30, &o));
    uint8_t ids[16];
    int n = answer_all(&a, &o, 40, ids);
    static const uint8_t want[] = { ANT_ID_ASSIGN, ANT_ID_CHANNEL_ID, ANT_ID_PERIOD, ANT_ID_RF_FREQ, ANT_ID_SEARCH_TIMEOUT, ANT_ID_OPEN };
    CHECK_EQ(n, 6);
    CHECK(!memcmp(ids, want, 6));
    CHECK_EQ(a.ch[0].st, ANT_CH_SEARCHING);
    /* extended broadcast: ch 0, HR page, flag 0x80, device 0x1234 type 120 trans 1 */
    ant_msg_t b = { ANT_ID_BROADCAST, 14, { 0, 0x04, 0, 0, 0, 0x10, 0x20, 5, 72, 0x80, 0x34, 0x12, 120, 1 } };
    ant_rx(&a, a.session, &b, 50, &o);
    CHECK(o.data && o.data_ch == 0 && o.data_id.num == 0x1234 && o.data_id.type == 120 && o.data_id.trans == 1);
    CHECK_EQ(a.ch[0].st, ANT_CH_TRACKING);
    antp_reading_t r;
    CHECK(antp_decode(ANTP_HR, o.page, &r) && r.has_hr && r.hr_bpm == 72);
    ant_msg_t ev = resp(0, 1, ANT_EV_GO_TO_SEARCH);
    ant_rx(&a, a.session, &ev, 60, &o);
    CHECK_EQ(a.ch[0].st, ANT_CH_SEARCHING);
    /* the search times out: the module closes the channel, the driver unassigns it */
    ev = resp(0, 1, ANT_EV_SEARCH_TIMEOUT); ant_rx(&a, a.session, &ev, 70, &o);
    ev = resp(0, 1, ANT_EV_CLOSED); ant_rx(&a, a.session, &ev, 70, &o);
    CHECK(o.n_tx == 1 && o.tx[0].id == ANT_ID_UNASSIGN);
    answer_all(&a, &o, 80, ids);
    CHECK_EQ(a.ch[0].st, ANT_CH_CLOSED);
    /* data on a closed channel is not delivered */
    ant_rx(&a, a.session, &b, 90, &o);
    CHECK(!o.data);
}

static void close_tracking(void)
{
    ant_t a; ant_out_t o; uint8_t ids[16];
    bring_up(&a, &o);
    ant_open(&a, 2, (ant_id_t){ 7, ANTP_POWER, 5 }, antp_period(ANTP_POWER), 0, &o);
    answer_all(&a, &o, 0, ids);
    ant_close(&a, 2, 100, &o);
    CHECK(o.n_tx == 1 && o.tx[0].id == ANT_ID_CLOSE);
    ant_msg_t r = resp(2, ANT_ID_CLOSE, ANT_OK);
    ant_rx(&a, a.session, &r, 110, &o);
    CHECK_EQ(o.n_tx, 0);                                   /* waits for the closed event */
    CHECK_EQ(a.ch[2].st, ANT_CH_CLOSING);
    r = resp(2, 1, ANT_EV_CLOSED);
    ant_rx(&a, a.session, &r, 120, &o);
    CHECK(o.n_tx == 1 && o.tx[0].id == ANT_ID_UNASSIGN);
    answer_all(&a, &o, 130, ids);
    CHECK_EQ(a.ch[2].st, ANT_CH_CLOSED);
}

/* L4: closed while its configuration is in flight. */
static void close_while_opening(void)
{
    ant_t a; ant_out_t o;
    bring_up(&a, &o);
    ant_open(&a, 1, (ant_id_t){ 0, ANTP_RADAR, 0 }, antp_period(ANTP_RADAR), 0, &o);
    CHECK_EQ(o.tx[0].id, ANT_ID_ASSIGN);
    ant_msg_t r = resp(1, ANT_ID_ASSIGN, ANT_OK);
    ant_rx(&a, a.session, &r, 5, &o);
    CHECK_EQ(o.tx[0].id, ANT_ID_CHANNEL_ID);
    ant_close(&a, 1, 6, &o);                               /* the channel id command is in flight */
    CHECK_EQ(o.n_tx, 0);
    r = resp(1, ANT_ID_CHANNEL_ID, ANT_OK);
    ant_rx(&a, a.session, &r, 7, &o);
    CHECK(o.n_tx == 1 && o.tx[0].id == ANT_ID_UNASSIGN);  /* assigned, never opened: unassign, no close */
    r = resp(1, ANT_ID_UNASSIGN, ANT_OK);
    ant_rx(&a, a.session, &r, 8, &o);
    CHECK_EQ(a.ch[1].st, ANT_CH_CLOSED);
    /* closed before its first command went out: nothing to undo */
    ant_open(&a, 3, (ant_id_t){ 0, ANTP_HR, 0 }, 8070, 9, &o);   /* assign for 3 goes out */
    ant_open(&a, 4, (ant_id_t){ 0, ANTP_HR, 0 }, 8070, 9, &o);   /* queued behind it */
    CHECK_EQ(o.n_tx, 0);
    ant_close(&a, 4, 10, &o);
    CHECK_EQ(a.ch[4].st, ANT_CH_CLOSED);
}

/* L4: an answer from before a reset arrives after it. */
static void stale_after_reset(void)
{
    ant_t a; ant_out_t o; uint8_t ids[16];
    bring_up(&a, &o);
    ant_open(&a, 0, (ant_id_t){ 0, ANTP_HR, 0 }, 8070, 100, &o);
    uint32_t old = a.session;
    ant_tick(&a, 100 + ANT_CMD_TIMEOUT_MS, &o);            /* the assign is never answered */
    CHECK(o.n_tx == 1 && o.tx[0].id == ANT_ID_RESET);
    CHECK(a.session != old);
    CHECK_EQ(a.resets, 1);
    ant_msg_t late = resp(0, ANT_ID_ASSIGN, ANT_OK);
    ant_rx(&a, old, &late, 700, &o);                       /* read after the reset, sent before it */
    CHECK_EQ(a.stale, 1);
    CHECK_EQ(a.st, ANT_RESETTING);
    CHECK_EQ(a.ch[0].st, ANT_CH_OPENING);
    CHECK_EQ(a.ch[0].step, 0);
    /* the same answer in the new session but before the startup message: still ignored */
    ant_rx(&a, a.session, &late, 710, &o);
    CHECK_EQ(a.ch[0].step, 0);
    ant_msg_t s = startup();
    ant_rx(&a, a.session, &s, 720, &o);
    answer_all(&a, &o, 730, ids);
    CHECK_EQ(a.ch[0].st, ANT_CH_SEARCHING);                /* the wanted channel came back */
    /* an answer to a command that is not in flight is dropped */
    ant_msg_t odd = resp(0, ANT_ID_PERIOD, ANT_OK);
    uint32_t st = a.stale;
    ant_rx(&a, a.session, &odd, 740, &o);
    CHECK_EQ(a.stale, st + 1);
    /* the module never starts up: try again */
    ant_power(&a, false, 800, &o);
    CHECK_EQ(a.ch[0].st, ANT_CH_CLOSED);
    ant_power(&a, true, 900, &o);
    ant_tick(&a, 900 + ANT_STARTUP_TIMEOUT_MS, &o);
    CHECK(o.n_tx == 1 && o.tx[0].id == ANT_ID_RESET);
}

static void no_key(void)
{
    ant_t a; ant_out_t o;
    ant_init(&a, NULL);
    ant_power(&a, true, 0, &o);
    CHECK_EQ(a.st, ANT_NO_KEY);
    CHECK_EQ(o.n_tx, 0);
    ant_open(&a, 0, (ant_id_t){ 0, ANTP_HR, 0 }, 8070, 0, &o);
    CHECK_EQ(o.n_tx, 0);
}

static void pages(void)
{
    antp_reading_t r;
    static const uint8_t power[8] = { 0x10, 9, 0xFF, 91, 0x10, 0x27, 0x2C, 0x01 };     /* 300 W at 91 rpm */
    CHECK(antp_decode(ANTP_POWER, power, &r) && r.has_power && r.power_w == 300 && r.has_cadence_rpm && r.cadence_rpm == 91);
    static const uint8_t power_nocad[8] = { 0x10, 9, 0xFF, 0xFF, 0, 0, 0xC8, 0 };
    CHECK(antp_decode(ANTP_POWER, power_nocad, &r) && r.power_w == 200 && !r.has_cadence_rpm);
    static const uint8_t torque[8] = { 0x12, 0, 0, 0, 0, 0, 0, 0 };
    CHECK(!antp_decode(ANTP_POWER, torque, &r));
    static const uint8_t spcad[8] = { 0x00, 0x04, 0x10, 0x00, 0x00, 0x08, 0x20, 0x01 };
    CHECK(antp_decode(ANTP_SPEED_CADENCE, spcad, &r));
    CHECK(r.m.has_crank && r.m.crank_evt == 0x400 && r.m.crank_revs == 16 && r.m.has_wheel && r.m.wheel_evt == 0x800 && r.m.wheel_revs == 0x120);
    static const uint8_t speed[8] = { 0x84, 0, 0, 0, 0x00, 0x04, 0x05, 0x00 };
    CHECK(antp_decode(ANTP_SPEED, speed, &r) && r.m.has_wheel && !r.m.has_crank && r.m.wheel_revs == 5);
    CHECK(antp_decode(ANTP_CADENCE, speed, &r) && r.m.has_crank && r.m.crank_revs == 5);

    /* radar page 48: slot 0 approaching on the left at 10 x 3.125 m closing 3 x 3.04 m/s, slot 1 fast on the right */
    static const uint8_t radar[8] = { 48, 0x09, 0x06, 0x0A, 0x05, 0x00, 0x53, 0x00 };
    antp_radar_page_t p;
    CHECK(antp_decode_radar(radar, &p) && p.first == 0);
    CHECK(p.t[0].threat == 1 && p.t[0].side == 2);
    CHECK_NEAR(p.t[0].range_m, 31.25, 1e-3);
    CHECK_NEAR(p.t[0].closing_mps, 9.12, 1e-3);
    CHECK(p.t[1].threat == 2 && p.t[1].side == 1);
    CHECK_NEAR(p.t[1].range_m, 62.5, 1e-3);
    CHECK_NEAR(p.t[1].closing_mps, 15.2, 1e-3);
    CHECK(p.t[2].threat == 0 && p.t[3].threat == 0);
    static const uint8_t radar_b[8] = { 49, 0, 0, 0, 0, 0, 0, 0 };
    CHECK(antp_decode_radar(radar_b, &p) && p.first == 4);
    CHECK(!antp_decode_radar(power, &p));
    CHECK_EQ(antp_period(ANTP_RADAR), 4084);
    CHECK_EQ(antp_period(34), 0);
}

int main(void)
{
    RUN(framing);
    RUN(open_and_track);
    RUN(close_tracking);
    RUN(close_while_opening);
    RUN(stale_after_reset);
    RUN(no_key);
    RUN(pages);
    return DONE();
}
