/* Screen mirror over USB CDC for the dev board without a panel (FIRMWARE §5.6). Not a public contract:
 * only the firmware and Tools/frame_viewer use it, and both compile this file. Format in
 * Tools/frame_viewer/README.md. All integers little-endian.
 *   device -> PC: "ORFB" seq:u32 x:u16 y:u16 w:u16 h:u16 fmt:u8 flags:u8 len:u32, then len bytes of pixels
 *   PC -> device: type:u8 len:u8, then len bytes (MIRROR_IN_KEY: key 0..4 = K1..K5, down 0/1;
 *                 MIRROR_IN_NMEA: raw GNSS bytes for the replay source) */
#ifndef OPENRIDE_MIRROR_H
#define OPENRIDE_MIRROR_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MIRROR_HDR 22
enum { MIRROR_RGB565 = 0 };               /* row-major, w*h little-endian RGB565 */
enum { MIRROR_LAST = 1 };                 /* flags: last rectangle of a frame */
enum { MIRROR_IN_KEY = 'K', MIRROR_IN_NMEA = 'N' };

typedef struct { uint32_t seq; uint16_t x, y, w, h; uint8_t fmt, flags; uint32_t len; } mirror_rect_t;

void mirror_header(uint8_t out[MIRROR_HDR], const mirror_rect_t *r);

typedef void (*mirror_rect_fn)(void *ctx, const mirror_rect_t *r, const uint8_t *px);
typedef struct {
    uint8_t hdr[MIRROR_HDR];
    size_t n;                 /* bytes of the current header or payload */
    bool in_payload;
    mirror_rect_t r;
    uint8_t *buf;             /* payload buffer from the caller */
    size_t cap;
    uint32_t dropped;         /* bytes skipped while resynchronising, oversized rectangles */
} mirror_rx_t;

void mirror_rx_init(mirror_rx_t *rx, uint8_t *buf, size_t cap);
void mirror_rx_feed(mirror_rx_t *rx, const uint8_t *b, size_t n, mirror_rect_fn on_rect, void *ctx);

/* PC -> device packets. */
size_t mirror_in_encode(uint8_t *out, uint8_t type, const void *payload, uint8_t len);   /* out: len + 2 bytes */
typedef void (*mirror_in_fn)(void *ctx, uint8_t type, const uint8_t *payload, uint8_t len);
typedef struct { enum { MIRROR_IN_WAIT_TYPE, MIRROR_IN_WAIT_LEN, MIRROR_IN_BODY } stage; uint8_t type, len, n, buf[255]; } mirror_in_t;
void mirror_in_feed(mirror_in_t *in, const uint8_t *b, size_t n, mirror_in_fn on_packet, void *ctx);

#endif
