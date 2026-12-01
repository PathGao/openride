#include "frag.h"
#include <string.h>

void frag_rx_reset(frag_rx_t *rx)
{
    rx->len = 0;
    rx->in_msg = rx->overflow = rx->seq_known = false;
    rx->next_seq = 0;
    rx->dropped = 0;
}

int frag_feed(frag_rx_t *rx, const uint8_t *p, size_t n, const uint8_t **msg, size_t *msg_len)
{
    if (n == 0) return FRAG_ERR_EMPTY;
    uint8_t h = p[0], seq = h & FRAG_SEQ;
    if (rx->seq_known && seq != rx->next_seq && rx->in_msg) {
        rx->dropped++;
        rx->in_msg = false;
    }
    rx->seq_known = true;
    rx->next_seq = (seq + 1) & FRAG_SEQ;

    if (h & FRAG_START) {
        if (rx->in_msg) rx->dropped++;
        rx->in_msg = true;
        rx->overflow = false;
        rx->len = 0;
    } else if (!rx->in_msg) {
        rx->dropped++;
        return FRAG_ERR_NO_START;
    }
    size_t d = n - 1;
    if (!rx->overflow && rx->len + d > FRAG_MAX_MESSAGE) {
        rx->overflow = true;
        rx->dropped++;
    }
    if (!rx->overflow) {
        memcpy(rx->buf + rx->len, p + 1, d);
        rx->len += d;
    }
    if (!(h & FRAG_END)) return rx->overflow ? FRAG_ERR_TOO_BIG : 0;
    rx->in_msg = false;
    if (rx->overflow) return FRAG_ERR_TOO_BIG;
    *msg = rx->buf;
    *msg_len = rx->len;
    return 1;
}
