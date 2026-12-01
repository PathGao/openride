/* ANT serial messages between the SF32 and the D52M network processor (research/ant-plus.md 4.1, 5.1):
 * SYNC 0xA4, LEN, ID, LEN data bytes, XOR of everything before. Message ids and event codes as in openant
 * base/message.py (MIT, B); the official "ANT Message Protocol and Usage" was not read. */
#ifndef OPENRIDE_ANT_MSG_H
#define OPENRIDE_ANT_MSG_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ANT_SYNC 0xA4
#define ANT_MAX_DATA 24       /* extended broadcast is 14; longer messages are refused and counted */

enum {
    ANT_ID_CHANNEL_EVENT = 0x40,  /* channel response or event: ch, msg id (1 = event), code */
    ANT_ID_UNASSIGN = 0x41, ANT_ID_ASSIGN = 0x42, ANT_ID_PERIOD = 0x43, ANT_ID_SEARCH_TIMEOUT = 0x44,
    ANT_ID_RF_FREQ = 0x45, ANT_ID_NETWORK_KEY = 0x46, ANT_ID_RESET = 0x4A, ANT_ID_OPEN = 0x4B, ANT_ID_CLOSE = 0x4C,
    ANT_ID_BROADCAST = 0x4E, ANT_ID_CHANNEL_ID = 0x51, ANT_ID_EXT_RX = 0x66, ANT_ID_STARTUP = 0x6F,
};
enum { ANT_OK = 0, ANT_EV_SEARCH_TIMEOUT = 1, ANT_EV_CLOSED = 7, ANT_EV_GO_TO_SEARCH = 8 };

typedef struct { uint8_t id, len; uint8_t d[ANT_MAX_DATA]; } ant_msg_t;

/* Bytes written to out, 0 when cap is too small. */
size_t ant_msg_encode(const ant_msg_t *m, uint8_t *out, size_t cap);

/* Byte-by-byte receiver. A bad checksum or length drops the message and hunts for the next SYNC. */
typedef struct { uint8_t st, n, sum; ant_msg_t m; uint32_t bad; } ant_rx_t;
/* true when r->m holds a complete, valid message. */
bool ant_rx_byte(ant_rx_t *r, uint8_t b);

#endif
