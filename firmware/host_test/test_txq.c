#include <string.h>
#include "check.h"
#include "txq.h"

static txq_t q;

/* Pull fragments until a message ends; return its first payload byte (the tag we put in). */
static int next_msg(uint16_t mtu, int *frags)
{
    uint8_t out[600];
    size_t n;
    int tag = -1;
    *frags = 0;
    while (txq_next_fragment(&q, mtu, out, &n) == 1) {
        (*frags)++;
        if (out[0] & 0x80) tag = out[1];
        if (out[0] & 0x40) return tag;
    }
    return -2;
}

static void push(txq_class_t c, uint8_t tag, size_t n)
{
    uint8_t m[TXQ_MSG_MAX];
    memset(m, tag, n);
    CHECK_EQ(txq_push(&q, c, m, n), 0);
}

static void strict_priority(void)
{
    int f;
    txq_init(&q);
    push(TXQ_FILE, 3, 10);
    push(TXQ_MAP_FRAME, 2, 10);
    push(TXQ_CONTROL, 1, 10);
    CHECK_EQ(next_msg(247, &f), 1);
    CHECK_EQ(next_msg(247, &f), 2);
    CHECK_EQ(next_msg(247, &f), 3);
    CHECK(txq_idle(&q));
}

/* A control message pushed while a chunk is going out waits for that one message only. */
static void control_waits_at_most_one_chunk(void)
{
    uint8_t out[600];
    size_t n;
    int f;
    txq_init(&q);
    push(TXQ_MAP_FRAME, 2, 243);   /* exactly one fragment at MTU 247 */
    push(TXQ_MAP_FRAME, 4, 243);
    CHECK_EQ(txq_next_fragment(&q, 247, out, &n), 1);
    CHECK_EQ(out[1], 2);
    push(TXQ_CONTROL, 1, 20);
    CHECK_EQ(next_msg(247, &f), 1);
    CHECK_EQ(next_msg(247, &f), 4);
}

/* A long control message is never interleaved with others. */
static void no_interleaving(void)
{
    uint8_t out[600];
    size_t n;
    int f;
    txq_init(&q);
    push(TXQ_FILE, 3, 1000);
    CHECK_EQ(txq_next_fragment(&q, 247, out, &n), 1);   /* first fragment of the file chunk */
    push(TXQ_CONTROL, 1, 10);
    CHECK_EQ(out[1], 3);
    CHECK_EQ(next_msg(247, &f), -1);                     /* rest of the started message, no new START */
    CHECK_EQ(f, 4);
    CHECK_EQ(next_msg(247, &f), 1);
}

static void sequence_continues_and_reset_clears(void)
{
    uint8_t out[600];
    size_t n;
    txq_init(&q);
    for (int i = 0; i < 70; i++) {
        push(TXQ_CONTROL, 1, 1);
        CHECK_EQ(txq_next_fragment(&q, 23, out, &n), 1);
        CHECK_EQ(out[0] & 0x3F, i % 64);
    }
    push(TXQ_CONTROL, 1, 1);
    txq_init(&q);                 /* disconnect */
    CHECK(txq_idle(&q));
    push(TXQ_CONTROL, 1, 1);
    CHECK_EQ(txq_next_fragment(&q, 23, out, &n), 1);
    CHECK_EQ(out[0] & 0x3F, 0);
}

static void full_and_bad_sizes(void)
{
    uint8_t m[1] = { 0 };
    txq_init(&q);
    for (unsigned i = 0; i < TXQ_SLOTS; i++) CHECK_EQ(txq_push(&q, TXQ_FILE, m, 1), 0);
    CHECK_EQ(txq_push(&q, TXQ_FILE, m, 1), TXQ_ERR_FULL);
    CHECK_EQ(txq_push(&q, TXQ_CONTROL, m, 0), TXQ_ERR_SIZE);
    CHECK_EQ(txq_push(&q, TXQ_CONTROL, m, TXQ_MSG_MAX + 1), TXQ_ERR_SIZE);
}

int main(void)
{
    RUN(strict_priority);
    RUN(control_waits_at_most_one_chunk);
    RUN(no_interleaving);
    RUN(sequence_continues_and_reset_clears);
    RUN(full_and_bad_sizes);
    return DONE();
}
