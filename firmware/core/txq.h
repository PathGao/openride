/* Three strict-priority send queues and fragmentation, PROTOCOL §5 and §6. */
#ifndef OPENRIDE_TXQ_H
#define OPENRIDE_TXQ_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { TXQ_CONTROL, TXQ_MAP_FRAME, TXQ_FILE, TXQ_CLASSES } txq_class_t;

#define TXQ_SLOTS   8u      /* messages per queue */
#define TXQ_MSG_MAX 2240u   /* >= openride_link_DeviceMsg_size (2236) */

enum { TXQ_ERR_FULL = -1, TXQ_ERR_SIZE = -2, TXQ_ERR_MTU = -3 };

typedef struct {
    uint8_t  data[TXQ_SLOTS][TXQ_MSG_MAX];
    uint16_t len[TXQ_SLOTS];
    uint8_t  head, count;
} txq_ring_t;

typedef struct {
    txq_ring_t q[TXQ_CLASSES];
    int      cur;        /* class whose head is being fragmented, -1 = none */
    size_t   cur_off;    /* bytes of that message already sent */
    uint8_t  seq;        /* next fragment sequence number, 0..63 */
} txq_t;

/* Also on disconnect: queued messages belong to the old connection (PROTOCOL §10.4). */
void txq_init(txq_t *q);
int  txq_push(txq_t *q, txq_class_t cls, const uint8_t *msg, size_t n);
/* Next fragment into out (capacity >= mtu - 3). Returns 1 with *n set, 0 when idle, <0 on bad MTU.
 * A started message is always finished before the next one is picked (no interleaving). */
int  txq_next_fragment(txq_t *q, uint16_t mtu, uint8_t *out, size_t *n);
bool txq_idle(const txq_t *q);

#endif
