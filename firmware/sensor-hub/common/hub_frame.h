/* UART framing between the main controller and the sensor hub (docs/SENSOR-HUB.md §3.1), shared by both sides:
 *   0xA5 0x5A | type | len (u16 LE) | len payload bytes | CRC-16/CCITT-FALSE (u16 LE) over type, len and payload
 * type HUB_FRAME_MSG carries one nanopb MainMsg or HubMsg; others are skipped by the receiver. */
#ifndef OPENRIDE_HUB_FRAME_H
#define OPENRIDE_HUB_FRAME_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HUB_PROTO_VERSION 1
#define HUB_MIN_PROTO_VERSION 1
#define HUB_SYNC0 0xA5
#define HUB_SYNC1 0x5A
#define HUB_FRAME_MAX 1024          /* payload bytes; MainMsg is at most 849 (hub.pb.h) */
#define HUB_FRAME_OVERHEAD 7

enum { HUB_FRAME_MSG = 0x01, HUB_FRAME_BOOT = 0x02 /* reserved: UART bootloader, §6 */ };

uint16_t hub_crc16(uint16_t crc, const uint8_t *d, size_t n);
/* Bytes written, 0 when cap is too small or n > HUB_FRAME_MAX. */
size_t hub_frame_encode(uint8_t type, const uint8_t *payload, size_t n, uint8_t *out, size_t cap);

/* Byte-by-byte receiver. A bad CRC or an oversize length drops the frame and hunts for the next sync. */
typedef struct {
    uint8_t st, type;
    uint16_t len, n, crc;
    uint8_t crc_lo;
    uint8_t buf[HUB_FRAME_MAX];
    uint32_t bad;                   /* frames dropped since init */
} hub_rx_t;
void hub_rx_init(hub_rx_t *r);
/* true when a complete frame is in r->type, r->buf[0..r->len). */
bool hub_rx_byte(hub_rx_t *r, uint8_t b);

#endif
