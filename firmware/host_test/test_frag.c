#include <string.h>
#include "check.h"
#include "frag.h"
#include "txq.h"

static frag_rx_t rx;
static txq_t tq;

static int feed(uint8_t h, const char *s, const uint8_t **msg, size_t *len)
{
    uint8_t b[300];
    b[0] = h;
    size_t n = strlen(s);
    memcpy(b + 1, s, n);
    return frag_feed(&rx, b, n + 1, msg, len);
}

static void single_fragment(void)
{
    const uint8_t *m;
    size_t l;
    frag_rx_reset(&rx);
    CHECK_EQ(feed(FRAG_START | FRAG_END | 5, "abc", &m, &l), 1);
    CHECK_EQ(l, 3);
    CHECK(!memcmp(m, "abc", 3));
}

static void multi_fragment(void)
{
    const uint8_t *m;
    size_t l;
    frag_rx_reset(&rx);
    CHECK_EQ(feed(FRAG_START | 63, "ab", &m, &l), 0);
    CHECK_EQ(feed(0, "cd", &m, &l), 0);              /* sequence wraps 63 -> 0 */
    CHECK_EQ(feed(FRAG_END | 1, "e", &m, &l), 1);
    CHECK_EQ(l, 5);
    CHECK(!memcmp(m, "abcde", 5));
    CHECK_EQ(rx.dropped, 0);
}

static void seq_gap_drops_half_message(void)
{
    const uint8_t *m;
    size_t l;
    frag_rx_reset(&rx);
    feed(FRAG_START | 0, "ab", &m, &l);
    CHECK(feed(2, "cd", &m, &l) < 0);                /* 1 skipped: half message gone, continuation dropped */
    CHECK_EQ(rx.dropped, 2);
    CHECK_EQ(feed(FRAG_START | FRAG_END | 3, "x", &m, &l), 1);   /* resyncs at the next START */
    CHECK_EQ(l, 1);
}

static void start_in_middle_restarts(void)
{
    const uint8_t *m;
    size_t l;
    frag_rx_reset(&rx);
    feed(FRAG_START | 0, "old", &m, &l);
    CHECK_EQ(feed(FRAG_START | FRAG_END | 1, "new", &m, &l), 1);
    CHECK(!memcmp(m, "new", 3));
    CHECK_EQ(rx.dropped, 1);
}

static void continuation_without_start(void)
{
    const uint8_t *m;
    size_t l;
    frag_rx_reset(&rx);
    CHECK_EQ(feed(FRAG_END | 4, "zz", &m, &l), FRAG_ERR_NO_START);
}

static void oversize_dropped(void)
{
    const uint8_t *m;
    size_t l;
    uint8_t b[201];
    memset(b, 'a', sizeof b);
    frag_rx_reset(&rx);
    int r = 0;
    for (unsigned i = 0; i * 200 <= FRAG_MAX_MESSAGE; i++) {
        b[0] = (uint8_t)((i == 0 ? FRAG_START : 0) | (i & FRAG_SEQ));
        r = frag_feed(&rx, b, sizeof b, &m, &l);
    }
    CHECK_EQ(r, FRAG_ERR_TOO_BIG);
    b[0] = FRAG_END | 41;
    CHECK_EQ(frag_feed(&rx, b, sizeof b, &m, &l), FRAG_ERR_TOO_BIG);
    CHECK_EQ(feed(FRAG_START | FRAG_END | 42, "ok", &m, &l), 1);
}

/* txq produces what frag reassembles, across MTUs. */
static void txq_to_frag_roundtrip(void)
{
    uint8_t msg[3000], out[600];
    for (size_t i = 0; i < sizeof msg; i++) msg[i] = (uint8_t)(i * 7);
    static const uint16_t mtus[] = { 23, 247, 517 };
    for (size_t k = 0; k < 3; k++) {
        txq_init(&tq);
        frag_rx_reset(&rx);
        CHECK_EQ(txq_push(&tq, TXQ_CONTROL, msg, TXQ_MSG_MAX), 0);
        size_t n;
        const uint8_t *m = NULL;
        size_t l = 0;
        int got = 0;
        while (txq_next_fragment(&tq, mtus[k], out, &n) == 1) {
            CHECK(n <= mtus[k] - 3u);
            if (frag_feed(&rx, out, n, &m, &l) == 1) got++;
        }
        CHECK_EQ(got, 1);
        CHECK_EQ(l, TXQ_MSG_MAX);
        CHECK(m && !memcmp(m, msg, TXQ_MSG_MAX));
    }
}

int main(void)
{
    RUN(single_fragment);
    RUN(multi_fragment);
    RUN(seq_gap_drops_half_message);
    RUN(start_in_middle_restarts);
    RUN(continuation_without_start);
    RUN(oversize_dropped);
    RUN(txq_to_frag_roundtrip);
    return DONE();
}
