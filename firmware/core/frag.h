/* Fragment reassembly, PROTOCOL §5. One fragment = 1-byte header + message bytes. */
#ifndef OPENRIDE_FRAG_H
#define OPENRIDE_FRAG_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FRAG_START 0x80u
#define FRAG_END   0x40u
#define FRAG_SEQ   0x3Fu
#define FRAG_MAX_MESSAGE 8192u   /* FIRMWARE §6; must stay >= openride_link_PhoneMsg_size */

enum {
    FRAG_ERR_EMPTY = -1,     /* zero-length ATT payload */
    FRAG_ERR_NO_START = -2,  /* continuation without a START: fragment dropped */
    FRAG_ERR_TOO_BIG = -3,   /* message exceeds FRAG_MAX_MESSAGE: dropped until next START */
};

typedef struct {
    uint8_t  buf[FRAG_MAX_MESSAGE];
    size_t   len;
    bool     in_msg;      /* a START was seen and END not yet */
    bool     overflow;    /* current message is being dropped */
    bool     seq_known;
    uint8_t  next_seq;
    uint32_t dropped;     /* half messages thrown away (seq gap, restart, overflow, no start) */
} frag_rx_t;

/* Clear on connect and disconnect (PROTOCOL §10.4); also clears the drop counter. */
void frag_rx_reset(frag_rx_t *rx);
/* 1 = a message is complete and *msg and *msg_len point into rx (valid until the next call),
 * 0 = need more fragments, <0 = this fragment was dropped. A sequence gap or a START in the
 * middle of a message drops the half message (counted in rx->dropped) and resyncs. */
int  frag_feed(frag_rx_t *rx, const uint8_t *att_payload, size_t n, const uint8_t **msg, size_t *msg_len);

#endif
