/* PROTOCOL §13.13 receive slot, cell by cell, and the interleavings FIRMWARE §16 lists for `voice`. */
#include <string.h>
#include "check.h"
#include "voice.h"

static voice_rx_t v;
static uint8_t data[200];

static voice_result_t feed(uint32_t clip, uint32_t seq, bool last, size_t len)
{
    voice_msg_t m = { clip, seq, last, 2, 0, seq == 0 ? 3000 : 0, data, len };
    memset(data, (int)(clip * 16 + seq), len);
    return voice_rx_feed(&v, &m);
}

static void idle_row(void)
{
    voice_rx_reset(&v);
    CHECK_EQ(feed(1, 1, false, 10), VOICE_DROPPED);       /* not seq 0 */
    CHECK_EQ(v.state, VOICE_IDLE);
    CHECK_EQ(feed(1, 0, false, 10), VOICE_NONE);
    CHECK_EQ(v.state, VOICE_RECEIVING);
}

static void receiving_row(void)
{
    voice_rx_reset(&v);
    feed(1, 0, false, 100);
    CHECK_EQ(feed(1, 1, false, 100), VOICE_NONE);          /* the expected next */
    CHECK_EQ(feed(1, 2, true, 50), VOICE_DONE);
    CHECK_EQ(v.n, 250);
    CHECK_EQ(v.duration_ms, 3000);
    CHECK_EQ(v.buf[0], 16);
    CHECK_EQ(v.buf[249], 18);
    CHECK_EQ(v.state, VOICE_IDLE);
    /* gap */
    feed(2, 0, false, 10);
    CHECK_EQ(feed(2, 2, false, 10), VOICE_DROPPED);
    CHECK_EQ(v.state, VOICE_IDLE);
    CHECK_EQ(feed(2, 3, true, 10), VOICE_DROPPED);         /* the rest of it goes too */
    /* wrong clip id */
    feed(3, 0, false, 10);
    CHECK_EQ(feed(4, 1, false, 10), VOICE_DROPPED);
    /* too long */
    voice_msg_t m = { 5, 0, false, 2, 0, 10001, data, 10 };
    CHECK_EQ(voice_rx_feed(&v, &m), VOICE_DROPPED);
    feed(6, 0, false, 200);
    uint32_t seq = 1;
    voice_result_t r = VOICE_NONE;
    while (r == VOICE_NONE) r = feed(6, seq++, false, 200);
    CHECK_EQ(r, VOICE_DROPPED);                             /* 24 KB */
    CHECK(seq * 200 > VOICE_MAX_BYTES);
}

/* A new seq 0 replaces the clip in progress; the old clip's last message arriving after it is dropped. */
static void old_last_after_new(void)
{
    voice_rx_reset(&v);
    feed(7, 0, false, 10);
    feed(7, 1, false, 10);
    CHECK_EQ(feed(8, 0, false, 20), VOICE_NONE);
    CHECK_EQ(feed(7, 2, true, 10), VOICE_DROPPED);          /* late, wrong clip: drops the new one as well */
    CHECK_EQ(v.state, VOICE_IDLE);
    voice_rx_reset(&v);
    feed(9, 0, false, 10);
    CHECK_EQ(feed(10, 0, true, 30), VOICE_DONE);
    CHECK_EQ(v.n, 30);
    CHECK_EQ(v.buf[0], (uint8_t)(10 * 16));
}

/* Disconnect while receiving: the slot is cleared, the next connection's seq 1 is not appended. */
static void disconnect(void)
{
    voice_rx_reset(&v);
    feed(1, 0, false, 10);
    voice_rx_reset(&v);
    CHECK_EQ(feed(1, 1, true, 10), VOICE_DROPPED);
}

int main(void)
{
    RUN(idle_row); RUN(receiving_row); RUN(old_last_after_new); RUN(disconnect);
    return DONE();
}
