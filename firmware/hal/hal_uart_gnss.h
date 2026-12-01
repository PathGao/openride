/* GNSS receiver, FIRMWARE §4 hal_uart_gnss and §7.1. Bytes come from the UART, or on the dev board without a
 * module from the replay source (NMEA sent by Tools/frame_viewer over the mirror link). */
#ifndef OPENRIDE_HAL_UART_GNSS_H
#define OPENRIDE_HAL_UART_GNSS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef void (*hal_gnss_rx_fn)(const uint8_t *b, size_t n, uint32_t t_ms);   /* t_ms: monotonic at receive */
/* true when a receiver UART exists; the replay source is always on. */
bool hal_gnss_open(uint32_t baud, hal_gnss_rx_fn on_rx);
void hal_gnss_power(bool on);
void hal_gnss_reset(bool held);                 /* RESET_N low while held (core/copro.h) */
int hal_gnss_write(const void *b, size_t n);

#endif
