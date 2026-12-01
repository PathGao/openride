/* PROTOCOL §11.4 and §11.5 cell by cell, plus interleavings where the test decides the order in
 * which asynchronous results (fs sync, checksum) come back. */
#include <string.h>
#include "check.h"
#include "proto/openride/link/common.pb.h"
#include "xfer.h"

#define OK       openride_link_ResultCode_RESULT_OK
#define BUSY     openride_link_ResultCode_RESULT_BUSY
#define NO_SPACE openride_link_ResultCode_RESULT_NO_SPACE
#define CHECKSUM openride_link_ResultCode_RESULT_CHECKSUM
#define STORAGE_BUSY openride_link_ResultCode_RESULT_STORAGE_BUSY
#define TIMEOUT  openride_link_ResultCode_RESULT_TIMEOUT

static xfer_actions_t a;
static const uint8_t DATA[4096];

static xfer_event_t E(xfer_event_kind_t k, uint32_t id) { xfer_event_t e = { .kind = k, .xfer_id = id }; return e; }

static xfer_event_t begin(uint32_t id, uint32_t total, bool map_frame, bool durable, uint32_t resume)
{
    xfer_event_t e = E(XEV_BEGIN, id);
    e.total_size = total;
    e.kind_map_frame = map_frame;
    e.durable = durable;
    e.resumable = durable;
    e.resume_offset = resume;
    e.window = 1000;
    e.code = OK;
    return e;
}

static xfer_event_t chunk(uint32_t id, uint32_t off, uint32_t len, uint32_t now)
{
    xfer_event_t e = E(XEV_CHUNK, id);
    e.offset = off;
    e.len = len;
    e.data = DATA;
    e.now_ms = now;
    return e;
}

static const xfer_action_t *find(xfer_action_kind_t k)
{
    for (int i = 0; i < a.n; i++) if (a.a[i].kind == k) return &a.a[i];
    return NULL;
}

/* ---------- receiver ---------- */

static void rx_begin_ready_or_reject(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t b = begin(1, 100, false, false, 0);
    b.code = NO_SPACE;
    CHECK_EQ(xfer_rx_step(&x, &b, &a), XFER_IDLE);
    CHECK(find(XACT_SEND_RESULT) && find(XACT_SEND_RESULT)->code == NO_SPACE);
    b.code = OK;
    CHECK_EQ(xfer_rx_step(&x, &b, &a), XFER_RECEIVING);
    CHECK(find(XACT_SEND_READY) && find(XACT_SEND_READY)->offset == 0 && find(XACT_SEND_READY)->window == 1000);
}

static void rx_idle_drops_chunk_and_rejects_end(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t c = chunk(1, 0, 10, 0);
    CHECK_EQ(xfer_rx_step(&x, &c, &a), XFER_IDLE);
    CHECK_EQ(a.n, 0);
    xfer_event_t e = E(XEV_END, 1);
    xfer_rx_step(&x, &e, &a);
    CHECK(find(XACT_SEND_DONE) && find(XACT_SEND_DONE)->code == openride_link_ResultCode_RESULT_BAD_REQUEST);
    xfer_event_t pc = E(XEV_PEER_CANCEL, 1);
    xfer_rx_step(&x, &pc, &a);
    CHECK_EQ(a.n, 0);
}

static void rx_in_order_acks_at_half_window(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t b = begin(1, 2000, true, false, 0);
    xfer_rx_step(&x, &b, &a);
    xfer_event_t c = chunk(1, 0, 400, 10);
    xfer_rx_step(&x, &c, &a);
    CHECK(find(XACT_WRITE) && !find(XACT_SEND_ACK));
    c = chunk(1, 400, 200, 20);
    xfer_rx_step(&x, &c, &a);
    CHECK(find(XACT_SEND_ACK) && find(XACT_SEND_ACK)->offset == 600 && !find(XACT_SEND_ACK)->gap);
}

static void rx_gap_duplicate_and_window(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t b = begin(1, 5000, true, false, 0);
    xfer_rx_step(&x, &b, &a);
    xfer_event_t c = chunk(1, 100, 100, 0);                 /* skipped 0..100 */
    xfer_rx_step(&x, &c, &a);
    CHECK(!find(XACT_WRITE));
    CHECK(find(XACT_SEND_ACK) && find(XACT_SEND_ACK)->gap && find(XACT_SEND_ACK)->offset == 0);
    c = chunk(1, 0, 100, 0);
    xfer_rx_step(&x, &c, &a);
    CHECK(find(XACT_WRITE));
    c = chunk(1, 0, 100, 0);                                /* duplicate: dropped without an Ack */
    xfer_rx_step(&x, &c, &a);
    CHECK_EQ(a.n, 0);
    c = chunk(1, 100, 1000, 0);                             /* beyond window 0+1000 */
    xfer_rx_step(&x, &c, &a);
    CHECK(!find(XACT_WRITE) && find(XACT_SEND_ACK) && find(XACT_SEND_ACK)->gap);
}

static void rx_idle_ack_after_200ms_and_timeout(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t b = begin(1, 5000, true, false, 0);
    xfer_rx_step(&x, &b, &a);
    xfer_event_t c = chunk(1, 0, 100, 1000);
    xfer_rx_step(&x, &c, &a);
    xfer_event_t t = E(XEV_TICK, 0);
    t.now_ms = 1150;
    xfer_rx_step(&x, &t, &a);
    CHECK(!find(XACT_SEND_ACK));
    t.now_ms = 1200;
    xfer_rx_step(&x, &t, &a);
    CHECK(find(XACT_SEND_ACK) && find(XACT_SEND_ACK)->offset == 100);
    t.now_ms = 1000 + XFER_RX_TIMEOUT_MS;
    CHECK_EQ(xfer_rx_step(&x, &t, &a), XFER_FAILED);
    CHECK(find(XACT_DROP_PART));                            /* MAP_FRAME is not resumable */
}

/* Disk kinds acknowledge only synced bytes. */
static void rx_durable_acks_after_sync(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t b = begin(3, 5000, false, true, 0);
    xfer_rx_step(&x, &b, &a);
    xfer_event_t c = chunk(3, 0, 600, 0);
    xfer_rx_step(&x, &c, &a);
    const xfer_action_t *s = find(XACT_SYNC);
    CHECK(s && !find(XACT_SEND_ACK));
    uint32_t gen = s->gen;
    c = chunk(3, 600, 100, 0);
    xfer_rx_step(&x, &c, &a);
    CHECK(!find(XACT_SYNC));                                /* one sync in flight at a time */
    xfer_event_t done = E(XEV_SYNCED, 3);
    done.gen = gen;
    done.offset = 600;
    xfer_rx_step(&x, &done, &a);
    CHECK(find(XACT_SEND_ACK) && find(XACT_SEND_ACK)->offset == 600);
}

static void rx_end_short_asks_for_rest(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t b = begin(1, 300, true, false, 0);
    xfer_rx_step(&x, &b, &a);
    xfer_event_t c = chunk(1, 0, 100, 0);
    xfer_rx_step(&x, &c, &a);
    xfer_event_t e = E(XEV_END, 1);
    CHECK_EQ(xfer_rx_step(&x, &e, &a), XFER_RECEIVING);
    CHECK(find(XACT_SEND_ACK) && find(XACT_SEND_ACK)->gap && find(XACT_SEND_ACK)->offset == 100);
}

static void rx_verify_ok_and_bad(void)
{
    /* Done carries the check result: a style that fails to parse is INCOMPATIBLE/BAD_REQUEST, not CHECKSUM */
    static const uint16_t res[] = { CHECKSUM, OK, openride_link_ResultCode_RESULT_INCOMPATIBLE };
    for (int i = 0; i < 3; i++) {
        bool ok = res[i] == OK;
        xfer_rx_t x;
        xfer_rx_init(&x);
        xfer_event_t b = begin(1, 100, true, false, 0);
        xfer_rx_step(&x, &b, &a);
        xfer_event_t c = chunk(1, 0, 100, 0);
        xfer_rx_step(&x, &c, &a);
        xfer_event_t e = E(XEV_END, 1);
        CHECK_EQ(xfer_rx_step(&x, &e, &a), XFER_VERIFYING);
        uint32_t gen = find(XACT_VERIFY)->gen;
        CHECK_EQ(xfer_rx_step(&x, &e, &a), XFER_VERIFYING); /* End resent: ignored */
        CHECK_EQ(a.n, 0);
        xfer_event_t v = E(XEV_VERIFIED, 1);
        v.gen = gen;
        v.code = res[i];
        CHECK_EQ(xfer_rx_step(&x, &v, &a), ok ? XFER_DONE : XFER_FAILED);
        CHECK(find(XACT_SEND_DONE) && find(XACT_SEND_DONE)->code == res[i]);
        CHECK(ok ? find(XACT_COMMIT) != NULL : find(XACT_DROP_PART) != NULL);
    }
}

static void rx_cancels_keep_resumable_part(void)
{
    xfer_event_kind_t kinds[] = { XEV_LOCAL_CANCEL, XEV_PEER_CANCEL, XEV_DISCONNECT };
    xfer_state_t want[] = { XFER_CANCELLED, XFER_CANCELLED, XFER_FAILED };
    for (int i = 0; i < 3; i++) {
        xfer_rx_t x;
        xfer_rx_init(&x);
        xfer_event_t b = begin(5, 5000, false, true, 0);
        xfer_rx_step(&x, &b, &a);
        xfer_event_t ev = E(kinds[i], 5);
        ev.code = STORAGE_BUSY;
        CHECK_EQ(xfer_rx_step(&x, &ev, &a), want[i]);
        CHECK(find(XACT_KEEP_PART));
        CHECK(kinds[i] == XEV_LOCAL_CANCEL ? find(XACT_SEND_CANCEL) && find(XACT_SEND_CANCEL)->code == STORAGE_BUSY
                                           : !find(XACT_SEND_CANCEL));
    }
}

/* Guard: a second non-MAP_FRAME transfer while one runs gets BUSY and does not disturb it. */
static void rx_second_transfer_busy(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t b = begin(1, 5000, false, true, 0);
    xfer_rx_step(&x, &b, &a);
    xfer_event_t b2 = begin(3, 100, false, true, 0);
    CHECK_EQ(xfer_rx_step(&x, &b2, &a), XFER_RECEIVING);
    CHECK(find(XACT_SEND_RESULT) && find(XACT_SEND_RESULT)->code == BUSY && find(XACT_SEND_RESULT)->xfer_id == 3);
    CHECK_EQ(x.id, 1);
    CHECK_EQ(xfer_rx_step(&x, &b, &a), XFER_RECEIVING);   /* same id again: Begin resend -> Ready */
    CHECK(find(XACT_SEND_READY));
}

/* Guard: terminal states drop late messages of the finished transfer. */
static void rx_terminal_drops_late_messages(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t b = begin(1, 100, true, false, 0);
    xfer_rx_step(&x, &b, &a);
    xfer_event_t pc = E(XEV_PEER_CANCEL, 1);
    xfer_rx_step(&x, &pc, &a);
    xfer_event_t c = chunk(1, 0, 100, 0);
    CHECK_EQ(xfer_rx_step(&x, &c, &a), XFER_CANCELLED);
    CHECK_EQ(a.n, 0);
    CHECK_EQ(xfer_rx_step(&x, &b, &a), XFER_CANCELLED);    /* late Begin resend of the same id */
    CHECK_EQ(a.n, 0);
    xfer_event_t b2 = begin(3, 100, true, false, 0);
    CHECK_EQ(xfer_rx_step(&x, &b2, &a), XFER_RECEIVING);   /* a new id starts normally */
}

/* L4: the old frame's chunk arrives after the new frame's Begin (new frame implicitly cancels). */
static void rx_new_frame_then_old_chunk(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t b = begin(41, 1000, true, false, 0);
    xfer_rx_step(&x, &b, &a);
    xfer_event_t c = chunk(41, 0, 100, 0);
    xfer_rx_step(&x, &c, &a);
    xfer_event_t b2 = begin(43, 1000, true, false, 0);
    CHECK_EQ(xfer_rx_step(&x, &b2, &a), XFER_RECEIVING);
    CHECK(find(XACT_DROP_PART) && find(XACT_DROP_PART)->xfer_id == 41);
    CHECK(find(XACT_SEND_READY) && find(XACT_SEND_READY)->xfer_id == 43);
    c = chunk(41, 100, 100, 0);
    xfer_rx_step(&x, &c, &a);
    CHECK_EQ(a.n, 0);                                      /* old frame's chunk: dropped */
    CHECK_EQ(x.received, 0);
}

/* L4: the old frame's checksum result comes back after the next frame started. */
static void rx_stale_verify_dropped(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t b = begin(41, 100, true, false, 0);
    xfer_rx_step(&x, &b, &a);
    xfer_event_t c = chunk(41, 0, 100, 0);
    xfer_rx_step(&x, &c, &a);
    xfer_event_t e = E(XEV_END, 41);
    xfer_rx_step(&x, &e, &a);
    uint32_t old_gen = find(XACT_VERIFY)->gen;
    xfer_event_t b2 = begin(43, 100, true, false, 0);
    CHECK_EQ(xfer_rx_step(&x, &b2, &a), XFER_RECEIVING);   /* new frame replaces the one being verified */
    xfer_event_t v = E(XEV_VERIFIED, 41);
    v.gen = old_gen;
    CHECK_EQ(xfer_rx_step(&x, &v, &a), XFER_RECEIVING);
    CHECK_EQ(a.n, 0);                                      /* no COMMIT of the stale frame */
    /* same id reused with an old generation is dropped too */
    xfer_event_t s = E(XEV_SYNCED, 43);
    s.gen = old_gen;
    xfer_rx_step(&x, &s, &a);
    CHECK_EQ(a.n, 0);
}

/* L4: disconnect during VERIFYING; the result still lands, no Done is sent; resume gives total size. */
static void rx_disconnect_while_verifying(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t b = begin(5, 100, false, true, 0);
    xfer_rx_step(&x, &b, &a);
    xfer_event_t c = chunk(5, 0, 100, 0);
    xfer_rx_step(&x, &c, &a);
    xfer_event_t e = E(XEV_END, 5);
    xfer_rx_step(&x, &e, &a);
    uint32_t gen = find(XACT_VERIFY)->gen;
    xfer_event_t d = E(XEV_DISCONNECT, 0);
    CHECK_EQ(xfer_rx_step(&x, &d, &a), XFER_VERIFYING);
    xfer_event_t v = E(XEV_VERIFIED, 5);
    v.gen = gen;
    v.code = OK;
    CHECK_EQ(xfer_rx_step(&x, &v, &a), XFER_DONE);
    CHECK(find(XACT_COMMIT) && !find(XACT_SEND_DONE));
    xfer_event_t again = begin(7, 100, false, true, 100);   /* reconnect, same sha256: fs says 100 held */
    CHECK_EQ(xfer_rx_step(&x, &again, &a), XFER_RECEIVING);
    CHECK(find(XACT_SEND_READY)->offset == 100);
    xfer_event_t e2 = E(XEV_END, 7);
    CHECK_EQ(xfer_rx_step(&x, &e2, &a), XFER_VERIFYING);   /* sender goes straight to End */
}

/* L4: peer cancels during VERIFYING: wait for the result and discard it. Local cancel waits too. */
static void rx_cancel_while_verifying(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t b = begin(5, 100, false, true, 0);
    xfer_rx_step(&x, &b, &a);
    xfer_event_t c = chunk(5, 0, 100, 0);
    xfer_rx_step(&x, &c, &a);
    xfer_event_t e = E(XEV_END, 5);
    xfer_rx_step(&x, &e, &a);
    uint32_t gen = find(XACT_VERIFY)->gen;
    xfer_event_t lc = E(XEV_LOCAL_CANCEL, 5);
    CHECK_EQ(xfer_rx_step(&x, &lc, &a), XFER_VERIFYING);
    xfer_event_t pc = E(XEV_PEER_CANCEL, 5);
    CHECK_EQ(xfer_rx_step(&x, &pc, &a), XFER_VERIFYING);
    xfer_event_t v = E(XEV_VERIFIED, 5);
    v.gen = gen;
    v.code = OK;
    CHECK_EQ(xfer_rx_step(&x, &v, &a), XFER_CANCELLED);
    CHECK(!find(XACT_COMMIT) && !find(XACT_SEND_DONE) && find(XACT_KEEP_PART));
}

/* L4: a sync result for the old transfer arrives after resume started a new one with the same id. */
static void rx_stale_sync_after_resume(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t b = begin(5, 5000, false, true, 0);
    xfer_rx_step(&x, &b, &a);
    xfer_event_t c = chunk(5, 0, 600, 0);
    xfer_rx_step(&x, &c, &a);
    uint32_t old = find(XACT_SYNC)->gen;
    xfer_event_t d = E(XEV_DISCONNECT, 0);
    xfer_rx_step(&x, &d, &a);
    xfer_event_t b2 = begin(9, 5000, false, true, 0);
    xfer_rx_step(&x, &b2, &a);
    xfer_event_t s = E(XEV_SYNCED, 9);
    s.gen = old;
    s.offset = 600;
    xfer_rx_step(&x, &s, &a);
    CHECK_EQ(a.n, 0);
    CHECK_EQ(x.durable, 0);
}

/* Guard: ids restart per connection, so after a disconnect the same id is a new transfer, not a late resend. */
static void rx_reconnect_reuses_id(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t b = begin(1, 5000, false, true, 0);
    xfer_rx_step(&x, &b, &a);
    xfer_event_t d = E(XEV_DISCONNECT, 0);
    CHECK_EQ(xfer_rx_step(&x, &d, &a), XFER_FAILED);
    xfer_event_t b2 = begin(1, 5000, false, true, 300);
    CHECK_EQ(xfer_rx_step(&x, &b2, &a), XFER_RECEIVING);
    CHECK(find(XACT_SEND_READY) && find(XACT_SEND_READY)->offset == 300);
}

/* L4: frame 5 is being verified, the link drops, the new connection starts another frame with id 5,
 * then the old checksum result arrives. Only the generation tells them apart. */
static void rx_stale_verify_same_id(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t b = begin(5, 100, true, false, 0);
    xfer_rx_step(&x, &b, &a);
    xfer_event_t c = chunk(5, 0, 100, 0);
    xfer_rx_step(&x, &c, &a);
    xfer_event_t e = E(XEV_END, 5);
    xfer_rx_step(&x, &e, &a);
    uint32_t old = find(XACT_VERIFY)->gen;
    xfer_event_t d = E(XEV_DISCONNECT, 0);
    xfer_rx_step(&x, &d, &a);
    CHECK_EQ(xfer_rx_step(&x, &b, &a), XFER_RECEIVING);   /* same id on the new connection */
    CHECK(find(XACT_SEND_READY));
    xfer_rx_step(&x, &c, &a);
    CHECK_EQ(xfer_rx_step(&x, &e, &a), XFER_VERIFYING);    /* the new frame is being verified too */
    xfer_event_t v = E(XEV_VERIFIED, 5);
    v.gen = old;
    v.code = OK;
    CHECK_EQ(xfer_rx_step(&x, &v, &a), XFER_VERIFYING);   /* old result: no COMMIT of the wrong frame */
    CHECK_EQ(a.n, 0);
}

/* A chunk running past total_size is refused like one beyond the window (PROTOCOL §11.3). */
static void rx_chunk_past_total(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_event_t b = begin(1, 150, true, false, 0);
    xfer_rx_step(&x, &b, &a);
    xfer_event_t c = chunk(1, 0, 200, 0);
    xfer_rx_step(&x, &c, &a);
    CHECK(!find(XACT_WRITE) && find(XACT_SEND_ACK) && find(XACT_SEND_ACK)->gap && find(XACT_SEND_ACK)->offset == 0);
    CHECK_EQ(x.received, 0);
}

/* ---------- sender ---------- */

static xfer_tx_t t;

static void tx_ready(uint32_t off, uint32_t win)
{
    xfer_event_t r = E(XEV_READY, 2);
    r.offset = off;
    r.window = win;
    xfer_tx_step(&t, &r, &a);
}

static xfer_event_t room(uint32_t len, uint32_t now) { xfer_event_t e = E(XEV_TX_ROOM, 0); e.len = len; e.now_ms = now; return e; }

static void tx_happy_path(void)
{
    xfer_tx_start(&t, 2, 500, 0, &a);
    CHECK(find(XACT_SEND_BEGIN));
    tx_ready(0, 400);
    CHECK_EQ(t.state, XFER_STREAMING);
    xfer_event_t r = room(229, 0);
    xfer_tx_step(&t, &r, &a);
    CHECK(find(XACT_SEND_CHUNK) && find(XACT_SEND_CHUNK)->offset == 0 && find(XACT_SEND_CHUNK)->len == 229);
    xfer_tx_step(&t, &r, &a);
    CHECK(find(XACT_SEND_CHUNK) && find(XACT_SEND_CHUNK)->len == 171);   /* window 400 caps it */
    xfer_tx_step(&t, &r, &a);
    CHECK_EQ(a.n, 0);                                                    /* window full: pause */
    xfer_event_t ack = E(XEV_ACK, 2);
    ack.offset = 400;
    ack.window = 400;
    xfer_tx_step(&t, &ack, &a);
    CHECK_EQ(xfer_tx_step(&t, &r, &a), XFER_END_SENT);
    CHECK(find(XACT_SEND_CHUNK) && find(XACT_SEND_CHUNK)->len == 100 && find(XACT_SEND_END));
    xfer_event_t d = E(XEV_DONE, 2);
    d.code = OK;
    CHECK_EQ(xfer_tx_step(&t, &d, &a), XFER_DONE);
}

static void tx_resume_at_total_sends_end(void)
{
    xfer_tx_start(&t, 2, 500, 0, &a);
    tx_ready(500, 4096);
    CHECK_EQ(t.state, XFER_END_SENT);
    CHECK(find(XACT_SEND_END));
}

static void tx_gap_goes_back(void)
{
    xfer_tx_start(&t, 2, 1000, 0, &a);
    tx_ready(0, 1000);
    xfer_event_t r = room(200, 0);
    for (int i = 0; i < 3; i++) xfer_tx_step(&t, &r, &a);
    xfer_event_t g = E(XEV_ACK, 2);
    g.offset = 200;
    g.window = 1000;
    g.gap = true;
    xfer_tx_step(&t, &g, &a);
    xfer_tx_step(&t, &r, &a);
    CHECK(find(XACT_SEND_CHUNK) && find(XACT_SEND_CHUNK)->offset == 200);
}

static void tx_end_sent_gap_back_to_streaming(void)
{
    xfer_tx_start(&t, 2, 200, 0, &a);
    tx_ready(0, 1000);
    xfer_event_t r = room(229, 0);
    xfer_tx_step(&t, &r, &a);
    CHECK_EQ(t.state, XFER_END_SENT);
    xfer_event_t g = E(XEV_ACK, 2);
    g.offset = 50;
    g.window = 1000;
    g.gap = true;
    CHECK_EQ(xfer_tx_step(&t, &g, &a), XFER_STREAMING);
    xfer_tx_step(&t, &r, &a);
    CHECK(find(XACT_SEND_CHUNK)->offset == 50);
}

/* A gap Ack at total_size leaves nothing to resend: the next room sends End instead of stalling. */
static void tx_gap_at_total_sends_end(void)
{
    xfer_tx_start(&t, 2, 1000, 0, &a);
    tx_ready(0, 4096);
    xfer_event_t r = room(400, 0);
    xfer_tx_step(&t, &r, &a);
    xfer_tx_step(&t, &r, &a);
    xfer_event_t g = E(XEV_ACK, 2);
    g.offset = 1000;
    g.window = 4096;
    g.gap = true;
    xfer_tx_step(&t, &g, &a);
    CHECK_EQ(xfer_tx_step(&t, &r, &a), XFER_END_SENT);
    CHECK(find(XACT_SEND_END) && !find(XACT_SEND_CHUNK));
}

static void tx_timeouts(void)
{
    /* Begin: resent, the third timeout fails */
    xfer_tx_start(&t, 2, 100, 0, &a);
    xfer_event_t k = E(XEV_TICK, 0);
    k.now_ms = 2000;
    xfer_tx_step(&t, &k, &a);
    CHECK(find(XACT_SEND_BEGIN));
    k.now_ms = 4000;
    xfer_tx_step(&t, &k, &a);
    k.now_ms = 6000;
    CHECK_EQ(xfer_tx_step(&t, &k, &a), XFER_FAILED);

    /* Streaming: go back to the acked offset, third time Cancel{TIMEOUT} */
    xfer_tx_start(&t, 2, 1000, 0, &a);
    tx_ready(0, 1000);
    xfer_event_t r = room(100, 0);
    xfer_tx_step(&t, &r, &a);
    k.now_ms = 1999;
    xfer_tx_step(&t, &k, &a);
    CHECK_EQ(t.sent, 100);                    /* not yet */
    k.now_ms = 2000;
    xfer_tx_step(&t, &k, &a);
    CHECK_EQ(t.sent, 0);
    r.now_ms = 2000;
    xfer_tx_step(&t, &r, &a);
    k.now_ms = 4000;
    xfer_tx_step(&t, &k, &a);
    r.now_ms = 4000;
    xfer_tx_step(&t, &r, &a);
    k.now_ms = 6000;
    CHECK_EQ(xfer_tx_step(&t, &k, &a), XFER_FAILED);
    CHECK(find(XACT_SEND_CANCEL) && find(XACT_SEND_CANCEL)->code == TIMEOUT);

    /* End: resend every 2 s, fail after 30 s */
    xfer_tx_start(&t, 2, 10, 0, &a);
    tx_ready(0, 1000);
    r.now_ms = 0;
    xfer_tx_step(&t, &r, &a);
    k.now_ms = 2000;
    xfer_tx_step(&t, &k, &a);
    CHECK(find(XACT_SEND_END));
    k.now_ms = 30000;
    CHECK_EQ(xfer_tx_step(&t, &k, &a), XFER_FAILED);
}

/* Guard: an idle stretch before the next chunk does not count as "no progress". */
static void tx_idle_time_is_not_timeout(void)
{
    xfer_tx_start(&t, 2, 1000, 0, &a);
    tx_ready(0, 1000);
    xfer_event_t r = room(100, 10000);
    xfer_tx_step(&t, &r, &a);
    xfer_event_t k = E(XEV_TICK, 0);
    k.now_ms = 10500;
    xfer_tx_step(&t, &k, &a);
    CHECK_EQ(t.sent, 100);
    CHECK_EQ(t.retries, 0);
}

/* Guard: Done before End is a protocol error. */
static void tx_done_while_streaming_fails(void)
{
    xfer_tx_start(&t, 2, 1000, 0, &a);
    tx_ready(0, 1000);
    xfer_event_t d = E(XEV_DONE, 2);
    d.code = OK;
    CHECK_EQ(xfer_tx_step(&t, &d, &a), XFER_FAILED);
}

static void tx_cancel_disconnect_result(void)
{
    xfer_event_kind_t k[] = { XEV_LOCAL_CANCEL, XEV_PEER_CANCEL, XEV_DISCONNECT, XEV_RESULT_ERR };
    xfer_state_t want[] = { XFER_CANCELLED, XFER_CANCELLED, XFER_FAILED, XFER_FAILED };
    for (int i = 0; i < 4; i++) {
        xfer_tx_start(&t, 2, 1000, 0, &a);
        xfer_event_t e = E(k[i], 2);
        CHECK_EQ(xfer_tx_step(&t, &e, &a), want[i]);
        CHECK_EQ(find(XACT_SEND_CANCEL) != NULL, i == 0);
        xfer_event_t r = E(XEV_READY, 2);
        CHECK_EQ(xfer_tx_step(&t, &r, &a), want[i]);    /* terminal: everything dropped */
        CHECK_EQ(a.n, 0);
    }
}

/* Both state machines talking to each other over a lossless link, with a gap injected. */
static void tx_rx_end_to_end(void)
{
    xfer_rx_t x;
    xfer_rx_init(&x);
    xfer_tx_start(&t, 2, 3000, 0, &a);
    xfer_event_t b = begin(2, 3000, false, false, 0);
    b.window = 1024;
    xfer_rx_step(&x, &b, &a);
    tx_ready(0, 1024);
    bool dropped_one = false;
    for (int step = 0; step < 200 && !xfer_terminal(t.state); step++) {
        xfer_event_t r = room(229, (uint32_t)step * 10);
        xfer_tx_step(&t, &r, &a);
        xfer_actions_t ta = a;
        for (int i = 0; i < ta.n; i++) {
            xfer_event_t ev;
            if (ta.a[i].kind == XACT_SEND_CHUNK) {
                if (!dropped_one && ta.a[i].offset == 458) { dropped_one = true; continue; }
                ev = chunk(2, ta.a[i].offset, ta.a[i].len, (uint32_t)step * 10);
            } else if (ta.a[i].kind == XACT_SEND_END) {
                ev = E(XEV_END, 2);
            } else continue;
            xfer_rx_step(&x, &ev, &a);
            xfer_actions_t ra = a;
            for (int j = 0; j < ra.n; j++) {
                xfer_event_t back;
                if (ra.a[j].kind == XACT_SEND_ACK) {
                    back = E(XEV_ACK, 2);
                    back.offset = ra.a[j].offset;
                    back.window = ra.a[j].window;
                    back.gap = ra.a[j].gap;
                } else if (ra.a[j].kind == XACT_VERIFY) {
                    xfer_event_t v = E(XEV_VERIFIED, 2);
                    v.gen = ra.a[j].gen;
                    xfer_rx_step(&x, &v, &a);
                    back = E(XEV_DONE, 2);
                    back.code = find(XACT_SEND_DONE)->code;
                } else continue;
                xfer_tx_step(&t, &back, &a);
            }
        }
        xfer_event_t tick = E(XEV_TICK, 0);
        tick.now_ms = (uint32_t)step * 10 + 300;
        xfer_rx_step(&x, &tick, &a);
        for (int j = 0; j < a.n; j++)
            if (a.a[j].kind == XACT_SEND_ACK) {
                xfer_event_t back = E(XEV_ACK, 2);
                back.offset = a.a[j].offset;
                back.window = a.a[j].window;
                back.gap = a.a[j].gap;
                xfer_actions_t keep = a;
                xfer_tx_step(&t, &back, &a);
                a = keep;
            }
    }
    CHECK(dropped_one);
    CHECK_EQ(t.state, XFER_DONE);
    CHECK_EQ(x.state, XFER_DONE);
    CHECK_EQ(x.received, 3000);
}

int main(void)
{
    RUN(rx_begin_ready_or_reject);
    RUN(rx_idle_drops_chunk_and_rejects_end);
    RUN(rx_in_order_acks_at_half_window);
    RUN(rx_gap_duplicate_and_window);
    RUN(rx_idle_ack_after_200ms_and_timeout);
    RUN(rx_durable_acks_after_sync);
    RUN(rx_end_short_asks_for_rest);
    RUN(rx_verify_ok_and_bad);
    RUN(rx_cancels_keep_resumable_part);
    RUN(rx_second_transfer_busy);
    RUN(rx_terminal_drops_late_messages);
    RUN(rx_new_frame_then_old_chunk);
    RUN(rx_stale_verify_dropped);
    RUN(rx_disconnect_while_verifying);
    RUN(rx_cancel_while_verifying);
    RUN(rx_stale_sync_after_resume);
    RUN(rx_reconnect_reuses_id);
    RUN(rx_stale_verify_same_id);
    RUN(rx_chunk_past_total);
    RUN(tx_happy_path);
    RUN(tx_resume_at_total_sends_end);
    RUN(tx_gap_goes_back);
    RUN(tx_end_sent_gap_back_to_streaming);
    RUN(tx_gap_at_total_sends_end);
    RUN(tx_timeouts);
    RUN(tx_idle_time_is_not_timeout);
    RUN(tx_done_while_streaming_fails);
    RUN(tx_cancel_disconnect_result);
    RUN(tx_rx_end_to_end);
    return DONE();
}
