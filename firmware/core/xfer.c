#include "xfer.h"
#include <string.h>
#include "proto/openride/link/common.pb.h"

#define OK        openride_link_ResultCode_RESULT_OK
#define BUSY      openride_link_ResultCode_RESULT_BUSY
#define BAD_REQ   openride_link_ResultCode_RESULT_BAD_REQUEST
#define TIMEOUT   openride_link_ResultCode_RESULT_TIMEOUT

bool xfer_terminal(xfer_state_t s) { return s == XFER_DONE || s == XFER_FAILED || s == XFER_CANCELLED; }

/* Every step emits at most 3 actions, well under XFER_MAX_ACTIONS. */
static xfer_action_t *act(xfer_actions_t *out, xfer_action_kind_t k, uint32_t id)
{
    xfer_action_t *a = &out->a[out->n < XFER_MAX_ACTIONS ? out->n++ : XFER_MAX_ACTIONS - 1];
    memset(a, 0, sizeof *a);
    a->kind = k;
    a->xfer_id = id;
    return a;
}

/* ---------------- receiver, §11.5 ---------------- */

void xfer_rx_init(xfer_rx_t *x) { memset(x, 0, sizeof *x); }

static void rx_ack(xfer_rx_t *x, uint32_t off, bool gap, xfer_actions_t *out)
{
    xfer_action_t *a = act(out, XACT_SEND_ACK, x->id);
    a->offset = off;
    a->window = x->window;
    a->gap = gap;
    x->acked = off;
}

/* Acknowledge what is safe to acknowledge: PSRAM kinds right away, disk kinds after fs syncs. */
static void rx_ack_received(xfer_rx_t *x, xfer_actions_t *out)
{
    if (!x->need_sync) { rx_ack(x, x->received, false, out); return; }
    if (x->sync_pending) return;
    xfer_action_t *a = act(out, XACT_SYNC, x->id);
    a->gen = x->gen;
    a->offset = x->received;
    x->sync_pending = true;
}

static void rx_stop(xfer_rx_t *x, xfer_state_t to, xfer_actions_t *out)
{
    act(out, x->resumable ? XACT_KEEP_PART : XACT_DROP_PART, x->id);
    x->state = to;
}

static void rx_begin(xfer_rx_t *x, const xfer_event_t *ev, xfer_actions_t *out)
{
    if (ev->code != OK) {
        act(out, XACT_SEND_RESULT, ev->xfer_id)->code = ev->code;
        return;
    }
    uint32_t gen = x->gen + 1;
    memset(x, 0, sizeof *x);
    x->gen = gen;
    x->id = ev->xfer_id;
    x->total = ev->total_size;
    x->window = ev->window;
    x->map_frame = ev->kind_map_frame;
    x->need_sync = ev->durable;
    x->resumable = ev->resumable;
    x->received = x->durable = x->acked = ev->resume_offset;
    x->last_chunk_ms = ev->now_ms;
    x->state = XFER_RECEIVING;
    xfer_action_t *a = act(out, XACT_SEND_READY, x->id);
    a->offset = ev->resume_offset;
    a->window = ev->window;
}

/* A Begin while busy: same id is a resend; a new MAP_FRAME replaces the old frame; anything else is BUSY. */
static void rx_begin_busy(xfer_rx_t *x, const xfer_event_t *ev, xfer_actions_t *out)
{
    if (ev->xfer_id == x->id && !x->disconnected) {   /* after a disconnect the same id is a new transfer */
        if (x->state == XFER_RECEIVING) {
            xfer_action_t *a = act(out, XACT_SEND_READY, x->id);
            a->offset = x->durable;
            a->window = x->window;
            x->acked = x->durable;
        }
        return;
    }
    if (x->map_frame && ev->kind_map_frame) {
        act(out, XACT_DROP_PART, x->id);
        x->state = XFER_IDLE;
        rx_begin(x, ev, out);
        return;
    }
    act(out, XACT_SEND_RESULT, ev->xfer_id)->code = BUSY;
}

static void rx_chunk(xfer_rx_t *x, const xfer_event_t *ev, xfer_actions_t *out)
{
    if (ev->offset < x->received) return;                          /* duplicate: drop silently */
    uint64_t end = (uint64_t)ev->offset + ev->len;
    if (ev->offset != x->received || end > (uint64_t)x->acked + x->window || end > x->total) {
        rx_ack(x, x->received, true, out);                         /* gap, beyond window or past total_size */
        return;
    }
    xfer_action_t *a = act(out, XACT_WRITE, x->id);
    a->offset = ev->offset;
    a->len = ev->len;
    a->data = ev->data;
    x->received += ev->len;
    if (!x->need_sync) x->durable = x->received;
    x->last_chunk_ms = ev->now_ms;
    if (x->received - x->acked >= x->window / 2) rx_ack_received(x, out);
}

static void rx_verified(xfer_rx_t *x, uint16_t code, xfer_actions_t *out)
{
    if (code == OK && x->peer_cancelled) {
        rx_stop(x, XFER_CANCELLED, out);
    } else if (code == OK) {
        act(out, XACT_COMMIT, x->id);
        if (!x->disconnected) act(out, XACT_SEND_DONE, x->id)->code = OK;
        x->state = XFER_DONE;
    } else {
        act(out, XACT_DROP_PART, x->id);
        if (!x->disconnected && !x->peer_cancelled) act(out, XACT_SEND_DONE, x->id)->code = code;   /* CHECKSUM, INCOMPATIBLE, BAD_REQUEST... */
        x->state = XFER_FAILED;
    }
    if (x->disconnected) x->id = 0;
}

xfer_state_t xfer_rx_step(xfer_rx_t *x, const xfer_event_t *ev, xfer_actions_t *out)
{
    out->n = 0;
    bool mine = ev->xfer_id == x->id;

    if (x->state == XFER_RECEIVING) {
        switch (ev->kind) {
        case XEV_BEGIN: rx_begin_busy(x, ev, out); break;
        case XEV_CHUNK: if (mine) rx_chunk(x, ev, out); break;
        case XEV_SYNCED:
            if (!mine || ev->gen != x->gen) break;                     /* stale result */
            x->sync_pending = false;
            if (ev->offset > x->durable) x->durable = ev->offset;
            rx_ack(x, x->durable, false, out);
            break;
        case XEV_TICK:
            if (ev->now_ms - x->last_chunk_ms >= XFER_RX_TIMEOUT_MS) rx_stop(x, XFER_FAILED, out);
            else if (x->received > x->acked && ev->now_ms - x->last_chunk_ms >= XFER_ACK_IDLE_MS)
                rx_ack_received(x, out);
            break;
        case XEV_END:
            if (!mine) break;
            if (x->received < x->total) { rx_ack(x, x->received, true, out); break; }
            act(out, XACT_VERIFY, x->id)->gen = x->gen;
            x->state = XFER_VERIFYING;
            break;
        case XEV_LOCAL_CANCEL:
            act(out, XACT_SEND_CANCEL, x->id)->code = ev->code;
            rx_stop(x, XFER_CANCELLED, out);
            break;
        case XEV_PEER_CANCEL: if (mine) rx_stop(x, XFER_CANCELLED, out); break;
        case XEV_DISCONNECT:  rx_stop(x, XFER_FAILED, out); x->id = 0; break;   /* ids restart per connection */
        default: break;
        }
    } else if (x->state == XFER_VERIFYING) {
        switch (ev->kind) {
        case XEV_BEGIN:       rx_begin_busy(x, ev, out); break;
        case XEV_PEER_CANCEL: if (mine) x->peer_cancelled = true; break;
        case XEV_DISCONNECT:  x->disconnected = true; break;
        case XEV_VERIFIED:    if (mine && ev->gen == x->gen) rx_verified(x, ev->code, out); break;
        default: break;   /* chunks, End resend, local cancel (handled by the result), stale results */
        }
    } else if (ev->kind == XEV_BEGIN) {                                 /* IDLE or terminal */
        if (!(xfer_terminal(x->state) && mine)) rx_begin(x, ev, out);  /* else: late resend, drop */
    } else if (ev->kind == XEV_END && x->state == XFER_IDLE) {
        act(out, XACT_SEND_DONE, ev->xfer_id)->code = BAD_REQ;
    } else if (ev->kind == XEV_DISCONNECT) {
        x->id = 0;
    }
    return x->state;
}

/* ---------------- sender, §11.4 ---------------- */

void xfer_tx_start(xfer_tx_t *x, uint32_t id, uint32_t total, uint32_t now_ms, xfer_actions_t *out)
{
    memset(x, 0, sizeof *x);
    x->state = XFER_BEGIN_SENT;
    x->id = id;
    x->total = total;
    x->last_progress_ms = now_ms;
    out->n = 0;
    act(out, XACT_SEND_BEGIN, id);
}

static void tx_end(xfer_tx_t *x, uint32_t now, xfer_actions_t *out)
{
    act(out, XACT_SEND_END, x->id);
    x->end_sent_ms = x->last_progress_ms = now;
    x->state = XFER_END_SENT;
}

static void tx_chunk(xfer_tx_t *x, uint32_t max, uint32_t now, xfer_actions_t *out)
{
    if (x->sent >= x->total) { tx_end(x, now, out); return; }    /* e.g. gap Ack at total_size */
    if (x->sent >= x->acked + x->window || max == 0) return;
    uint32_t len = max, room = x->acked + x->window - x->sent;
    if (len > x->total - x->sent) len = x->total - x->sent;
    if (len > room) len = room;
    if (x->sent == x->acked) x->last_progress_ms = now;            /* timer runs only while data is outstanding */
    xfer_action_t *a = act(out, XACT_SEND_CHUNK, x->id);
    a->offset = x->sent;
    a->len = len;
    x->sent += len;
    if (x->sent == x->total) tx_end(x, now, out);
}

xfer_state_t xfer_tx_step(xfer_tx_t *x, const xfer_event_t *ev, xfer_actions_t *out)
{
    out->n = 0;
    if (xfer_terminal(x->state)) return x->state;
    bool mine = ev->xfer_id == x->id;
    uint32_t now = ev->now_ms;

    switch (ev->kind) {                       /* columns that behave the same in every state */
    case XEV_LOCAL_CANCEL:
        act(out, XACT_SEND_CANCEL, x->id)->code = ev->code;
        x->state = XFER_CANCELLED;
        return x->state;
    case XEV_PEER_CANCEL: if (mine) x->state = XFER_CANCELLED; return x->state;
    case XEV_DISCONNECT:  x->state = XFER_FAILED; return x->state;
    case XEV_RESULT_ERR:  if (mine) x->state = XFER_FAILED; return x->state;
    default: break;
    }

    switch (x->state) {
    case XFER_BEGIN_SENT:
        if (ev->kind == XEV_READY && mine) {
            x->sent = x->acked = ev->offset;
            x->window = ev->window;
            x->retries = 0;
            x->last_progress_ms = now;
            x->state = XFER_STREAMING;
            if (x->sent >= x->total) tx_end(x, now, out);           /* receiver already has it all */
        } else if (ev->kind == XEV_TICK && now - x->last_progress_ms >= XFER_TX_RETRY_MS) {
            if (++x->retries >= XFER_TX_RETRIES) { x->state = XFER_FAILED; break; }
            act(out, XACT_SEND_BEGIN, x->id);
            x->last_progress_ms = now;
        }
        break;

    case XFER_STREAMING:
        if (ev->kind == XEV_ACK && mine) {
            x->window = ev->window;
            if (ev->offset > x->acked) { x->acked = ev->offset; x->retries = 0; x->last_progress_ms = now; }
            if (ev->gap) x->sent = ev->offset;                       /* go back N */
        } else if (ev->kind == XEV_TX_ROOM) {
            tx_chunk(x, ev->len, now, out);
        } else if (ev->kind == XEV_TICK && x->acked < x->sent && now - x->last_progress_ms >= XFER_TX_RETRY_MS) {
            if (++x->retries >= XFER_TX_RETRIES) {
                act(out, XACT_SEND_CANCEL, x->id)->code = TIMEOUT;
                x->state = XFER_FAILED;
                break;
            }
            x->sent = x->acked;
            x->last_progress_ms = now;
        } else if (ev->kind == XEV_DONE && mine) {
            x->state = XFER_FAILED;                                  /* Done before End: protocol error */
        }
        break;

    case XFER_END_SENT:
        if (ev->kind == XEV_ACK && mine && ev->gap) {
            x->sent = ev->offset;
            if (ev->offset > x->acked) x->acked = ev->offset;
            x->window = ev->window;
            x->last_progress_ms = now;
            x->state = XFER_STREAMING;
        } else if (ev->kind == XEV_DONE && mine) {
            x->state = ev->code == OK ? XFER_DONE : XFER_FAILED;
        } else if (ev->kind == XEV_TICK) {
            if (now - x->end_sent_ms >= XFER_END_TOTAL_MS) x->state = XFER_FAILED;
            else if (now - x->last_progress_ms >= XFER_TX_RETRY_MS) {
                act(out, XACT_SEND_END, x->id);
                x->last_progress_ms = now;
            }
        }
        break;
    default: break;
    }
    return x->state;
}
