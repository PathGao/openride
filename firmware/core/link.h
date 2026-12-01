/* Envelope codec over the nanopb code generated from proto/ (PROTOCOL §7). */
#ifndef OPENRIDE_LINK_H
#define OPENRIDE_LINK_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "proto/openride/link/link.pb.h"

/* Data bytes of one TransferChunk so that the whole DeviceMsg/PhoneMsg fits one fragment (PROTOCOL §6). */
#define LINK_CHUNK_OVERHEAD 14u
static inline uint32_t link_chunk_data_len(uint16_t mtu) { return mtu > 3 + 1 + LINK_CHUNK_OVERHEAD ? mtu - 3u - 1u - LINK_CHUNK_OVERHEAD : 0; }

/* Return true on success. Decoding failures are dropped and logged by the caller (PROTOCOL §8). */
bool link_decode_phone(const uint8_t *buf, size_t n, openride_link_PhoneMsg *out);
bool link_encode_device(const openride_link_DeviceMsg *msg, uint8_t *buf, size_t cap, size_t *n);
/* The other direction, for tests and the PC simulator's fake phone. */
bool link_encode_phone(const openride_link_PhoneMsg *msg, uint8_t *buf, size_t cap, size_t *n);
bool link_decode_device(const uint8_t *buf, size_t n, openride_link_DeviceMsg *out);

/* Raster base map size for a panel (PROTOCOL §13.4): a square that covers the screen at any rotation, plus 10 % to pan
 * in: ceil(diagonal x 1.1) rounded up to a multiple of 16. 240x320 -> 448, 320x480 -> 640. The phone computes the same
 * from DeviceHello.display_width / display_height (android core/map/FrameSize.kt). */
uint32_t link_map_frame_side(uint32_t w, uint32_t h);
/* DeviceHello's panel fields: its size, and the largest frame it takes (side x side RGB565). */
void link_hello_display(openride_link_DeviceHello *d, uint32_t w, uint32_t h);

#endif
