/* D52M ANT network processor, FIRMWARE §4 hal_ant (research/ant-plus.md 4.1): USART3 at 115200 with CTS on
 * PA20/PA28/PA29; power, reset, sleep and suspend on the TCA9535. Raw bytes in both directions; core/ant_msg.c
 * frames them. Every received chunk carries the session that was current when it arrived (core/ant.h), so the
 * ant thread can drop what the module said before its last reset. */
#ifndef OPENRIDE_HAL_ANT_H
#define OPENRIDE_HAL_ANT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef void (*hal_ant_rx_fn)(uint32_t session, const uint8_t *b, size_t n);   /* interrupt context: post, do not block */
/* false when the board has no module. */
bool hal_ant_open(hal_ant_rx_fn on_rx);
void hal_ant_power(bool on);
void hal_ant_reset(bool held);                  /* RESETn low while held (core/copro.h) */
/* The session to stamp received bytes with from now on. */
void hal_ant_session(uint32_t session);
int hal_ant_write(const void *b, size_t n);

#endif
