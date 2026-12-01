#include "txq.h"
#include <string.h>
#include "frag.h"

void txq_init(txq_t *q) { memset(q, 0, sizeof *q); q->cur = -1; }

int txq_push(txq_t *q, txq_class_t cls, const uint8_t *msg, size_t n)
{
    if (cls >= TXQ_CLASSES || n == 0 || n > TXQ_MSG_MAX) return TXQ_ERR_SIZE;
    txq_ring_t *r = &q->q[cls];
    if (r->count == TXQ_SLOTS) return TXQ_ERR_FULL;
    unsigned slot = (r->head + r->count) % TXQ_SLOTS;
    memcpy(r->data[slot], msg, n);
    r->len[slot] = (uint16_t)n;
    r->count++;
    return 0;
}

bool txq_idle(const txq_t *q)
{
    for (int c = 0; c < TXQ_CLASSES; c++)
        if (q->q[c].count) return false;
    return true;
}

int txq_next_fragment(txq_t *q, uint16_t mtu, uint8_t *out, size_t *n)
{
    if (mtu < 5) return TXQ_ERR_MTU;
    if (q->cur < 0) {
        for (int c = 0; c < TXQ_CLASSES; c++)
            if (q->q[c].count) { q->cur = c; q->cur_off = 0; break; }
        if (q->cur < 0) return 0;
    }
    txq_ring_t *r = &q->q[q->cur];
    size_t len = r->len[r->head], room = (size_t)mtu - 3 - 1, d = len - q->cur_off;
    if (d > room) d = room;
    uint8_t h = q->seq;
    if (q->cur_off == 0) h |= FRAG_START;
    if (q->cur_off + d == len) h |= FRAG_END;
    out[0] = h;
    memcpy(out + 1, r->data[r->head] + q->cur_off, d);
    *n = d + 1;
    q->seq = (q->seq + 1) & FRAG_SEQ;
    q->cur_off += d;
    if (q->cur_off == len) {
        r->head = (r->head + 1) % TXQ_SLOTS;
        r->count--;
        q->cur = -1;
    }
    return 1;
}
