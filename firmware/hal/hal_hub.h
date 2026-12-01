/* nRF54L sensor hub, FIRMWARE §4 hal_hub (docs/SENSOR-HUB.md §3.1, §6.4): UART 1 Mbaud 8N1 with RTS/CTS, a supply
 * switch and the hub's nRESET. Raw bytes both ways; sensor-hub/common/hub_frame.c frames them. Every received chunk
 * carries the session that was current when it arrived, so the hub thread drops what the hub said before its last
 * reset. */
#ifndef OPENRIDE_HAL_HUB_H
#define OPENRIDE_HAL_HUB_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef void (*hal_hub_rx_fn)(uint32_t session, const uint8_t *b, size_t n);   /* interrupt context: post, do not block */
/* false when the board has no hub. */
bool hal_hub_open(hal_hub_rx_fn on_rx);
void hal_hub_power(bool on);
void hal_hub_reset(bool held);                  /* nRESET low while held (core/copro.h) */
/* The session to stamp received bytes with from now on. */
void hal_hub_session(uint32_t session);
int hal_hub_write(const void *b, size_t n);

#endif
