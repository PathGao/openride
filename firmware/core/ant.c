#include "ant.h"
#include <string.h>

#define OPEN_STEPS 6             /* assign, channel id, period, frequency, search timeout, open */

static void clear(ant_out_t *o) { o->n_tx = 0; o->data = false; }

static void send(ant_t *a, ant_out_t *o, uint8_t id, uint8_t ch, const uint8_t *d, uint8_t n, uint32_t now, bool wait)
{
    ant_msg_t *m = &o->tx[o->n_tx++];
    m->id = id;
    m->len = n;
    memcpy(m->d, d, n);
    if (wait) { a->waiting = true; a->wait_id = id; a->wait_ch = ch; }
    a->since_ms = now;
}

/* Reset the module; channels that are wanted are configured again once it is up. */
static void restart(ant_t *a, uint32_t now, ant_out_t *o)
{
    a->session++;
    a->waiting = false;
    a->setup_step = 0;
    for (int i = 0; i < ANT_CHANNELS; i++) {
        ant_ch_t *c = &a->ch[i];
        bool want = c->st != ANT_CH_CLOSED && c->st != ANT_CH_CLOSING && !c->close_req;
        c->st = want ? ANT_CH_OPENING : ANT_CH_CLOSED;
        c->step = 0;
        c->close_req = false;
    }
    if (!a->have_key) { a->st = ANT_NO_KEY; return; }
    a->st = ANT_RESETTING;
    uint8_t z = 0;
    send(a, o, ANT_ID_RESET, 0, &z, 1, now, false);
}

static void pump(ant_t *a, uint32_t now, ant_out_t *o)
{
    if (a->waiting || o->n_tx == (int)(sizeof o->tx / sizeof o->tx[0])) return;
    if (a->st == ANT_SETUP) {
        uint8_t d[9] = { 0 };
        if (a->setup_step == 0) { memcpy(d + 1, a->key, 8); send(a, o, ANT_ID_NETWORK_KEY, 0, d, 9, now, true); }
        else { d[1] = 1; send(a, o, ANT_ID_EXT_RX, 0, d, 2, now, true); }   /* broadcasts carry the device id */
        return;
    }
    if (a->st != ANT_READY) return;
    for (uint8_t i = 0; i < ANT_CHANNELS; i++) {
        ant_ch_t *c = &a->ch[i];
        if (c->st == ANT_CH_OPENING) {
            uint8_t d[5] = { i };
            switch (c->step) {
            case 0: d[1] = 0x00; d[2] = 0; send(a, o, ANT_ID_ASSIGN, i, d, 3, now, true); break;   /* bidirectional slave, network 0 */
            case 1: d[1] = (uint8_t)c->want.num; d[2] = (uint8_t)(c->want.num >> 8); d[3] = c->want.type; d[4] = c->want.trans;
                    send(a, o, ANT_ID_CHANNEL_ID, i, d, 5, now, true); break;
            case 2: d[1] = (uint8_t)c->period; d[2] = (uint8_t)(c->period >> 8); send(a, o, ANT_ID_PERIOD, i, d, 3, now, true); break;
            case 3: d[1] = ANT_RF_FREQ; send(a, o, ANT_ID_RF_FREQ, i, d, 2, now, true); break;
            case 4: d[1] = ANT_SEARCH_TIMEOUT; send(a, o, ANT_ID_SEARCH_TIMEOUT, i, d, 2, now, true); break;
            default: send(a, o, ANT_ID_OPEN, i, d, 1, now, true); break;
            }
            return;
        }
        if (c->st == ANT_CH_CLOSING && c->step != 1) {
            uint8_t d[1] = { i };
            if (c->step == 0) { send(a, o, ANT_ID_CLOSE, i, d, 1, now, true); c->step = 1; }
            else send(a, o, ANT_ID_UNASSIGN, i, d, 1, now, true);
            return;
        }
    }
}

void ant_init(ant_t *a, const uint8_t key[8])
{
    memset(a, 0, sizeof *a);
    if (key) { memcpy(a->key, key, 8); a->have_key = true; }
}

void ant_power(ant_t *a, bool on, uint32_t now, ant_out_t *o)
{
    clear(o);
    if (on) { if (a->st == ANT_OFF) restart(a, now, o); return; }
    a->session++;
    a->st = ANT_OFF;
    a->waiting = false;
    for (int i = 0; i < ANT_CHANNELS; i++) a->ch[i] = (ant_ch_t){ 0 };
}

bool ant_open(ant_t *a, uint8_t ch, ant_id_t want, uint16_t period, uint32_t now, ant_out_t *o)
{
    clear(o);
    if (ch >= ANT_CHANNELS || a->ch[ch].st != ANT_CH_CLOSED) return false;
    a->ch[ch] = (ant_ch_t){ .st = ANT_CH_OPENING, .want = want, .period = period };
    pump(a, now, o);
    return true;
}

void ant_close(ant_t *a, uint8_t ch, uint32_t now, ant_out_t *o)
{
    clear(o);
    if (ch >= ANT_CHANNELS) return;
    ant_ch_t *c = &a->ch[ch];
    if (c->st == ANT_CH_OPENING) {
        if (a->waiting && a->wait_ch == ch && a->st == ANT_READY) c->close_req = true;   /* settled when the answer comes */
        else if (c->step == 0 || a->st != ANT_READY) { c->st = ANT_CH_CLOSED; c->close_req = false; }
        else { c->st = ANT_CH_CLOSING; c->step = 2; }                                    /* assigned, never opened */
    } else if (c->st == ANT_CH_SEARCHING || c->st == ANT_CH_TRACKING) {
        if (a->waiting && a->wait_ch == ch) c->close_req = true;
        else { c->st = ANT_CH_CLOSING; c->step = 0; }
    }
    pump(a, now, o);
}

static void on_answer(ant_t *a, ant_ch_t *c, uint8_t code)
{
    if (a->st == ANT_SETUP) return;                    /* handled by the caller */
    if (c->st == ANT_CH_OPENING) {
        if (code != ANT_OK) { c->st = c->step ? ANT_CH_CLOSING : ANT_CH_CLOSED; c->step = 2; c->close_req = false; return; }
        if (++c->step < OPEN_STEPS) {
            if (c->close_req) { c->st = ANT_CH_CLOSING; c->step = 2; c->close_req = false; }
            return;
        }
        c->st = ANT_CH_SEARCHING;
        if (c->close_req) { c->st = ANT_CH_CLOSING; c->step = 0; c->close_req = false; }
    } else if (c->st == ANT_CH_CLOSING) {
        if (c->step == 1 && code != ANT_OK) c->step = 2;   /* already closed (search timeout): unassign */
        else if (c->step == 2) c->st = ANT_CH_CLOSED;
    }
}

void ant_rx(ant_t *a, uint32_t session, const ant_msg_t *m, uint32_t now, ant_out_t *o)
{
    clear(o);
    if (session != a->session || a->st == ANT_OFF || a->st == ANT_NO_KEY) { a->stale++; return; }
    if (a->st == ANT_RESETTING) {
        if (m->id == ANT_ID_STARTUP) { a->st = ANT_SETUP; a->setup_step = 0; pump(a, now, o); }
        return;
    }
    if (m->id == ANT_ID_CHANNEL_EVENT && m->len >= 3) {
        uint8_t ch = m->d[0], id = m->d[1], code = m->d[2];
        if (id != 1) {                                 /* a response: only to the command in flight */
            if (!a->waiting || id != a->wait_id || ch != a->wait_ch) { a->stale++; return; }
            a->waiting = false;
            if (a->st == ANT_SETUP) {
                if (code != ANT_OK) { a->resets++; restart(a, now, o); return; }
                if (++a->setup_step == 2) a->st = ANT_READY;
            } else if (ch < ANT_CHANNELS) {
                on_answer(a, &a->ch[ch], code);
            }
        } else if (ch < ANT_CHANNELS) {
            ant_ch_t *c = &a->ch[ch];
            if (code == ANT_EV_CLOSED && (c->st == ANT_CH_SEARCHING || c->st == ANT_CH_TRACKING ||
                                         (c->st == ANT_CH_CLOSING && c->step == 1))) {
                c->st = ANT_CH_CLOSING; c->step = 2;
            } else if (code == ANT_EV_GO_TO_SEARCH && c->st == ANT_CH_TRACKING) {
                c->st = ANT_CH_SEARCHING;
            }
        }
    } else if (m->id == ANT_ID_BROADCAST && m->len >= 9 && m->d[0] < ANT_CHANNELS) {
        ant_ch_t *c = &a->ch[m->d[0]];
        if (c->st != ANT_CH_SEARCHING && c->st != ANT_CH_TRACKING) { a->stale++; return; }
        c->st = ANT_CH_TRACKING;
        o->data = true;
        o->data_ch = m->d[0];
        memcpy(o->page, m->d + 1, 8);
        o->data_id = (ant_id_t){ 0 };
        if (m->len >= 14 && (m->d[9] & 0x80)) {
            o->data_id = (ant_id_t){ (uint16_t)(m->d[10] | m->d[11] << 8), m->d[12], m->d[13] };
            c->got = o->data_id;
        }
    } else if (m->id == ANT_ID_STARTUP) {             /* the module reset by itself: start over */
        a->resets++;
        restart(a, now, o);
        return;
    }
    pump(a, now, o);
}

void ant_tick(ant_t *a, uint32_t now, ant_out_t *o)
{
    clear(o);
    uint32_t limit = a->st == ANT_RESETTING ? ANT_STARTUP_TIMEOUT_MS : ANT_CMD_TIMEOUT_MS;
    if ((a->waiting || a->st == ANT_RESETTING) && now - a->since_ms >= limit) { a->resets++; restart(a, now, o); return; }
    pump(a, now, o);
}
