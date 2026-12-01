/* D52M network processor driver (research/ant-plus.md 5.1): module reset, ANT+ network key, slave channels that
 * search for and track ANT+ sensors. Pure logic: the ant thread feeds received messages and ticks, and sends
 * out->tx over hal_ant.
 *
 * One command is in flight at a time; the module answers each with a channel response. Every power-up or reset
 * bumps `session`; the HAL stamps received bytes with the session they arrived in, so an answer sent before a reset
 * and read after it is dropped (workspace rule L3). A command with no answer within ANT_CMD_TIMEOUT_MS resets the
 * module, and channels that were wanted are configured again.
 *
 * The network key is not in the repository (FIRMWARE §8.1): the caller passes it from the local build config. */
#ifndef OPENRIDE_ANT_H
#define OPENRIDE_ANT_H
#include <stdbool.h>
#include <stdint.h>
#include "ant_msg.h"

#define ANT_CHANNELS 8
#define ANT_CMD_TIMEOUT_MS 500
#define ANT_STARTUP_TIMEOUT_MS 2000
#define ANT_RF_FREQ 57             /* 2457 MHz, the ANT+ frequency */
#define ANT_SEARCH_TIMEOUT 12      /* x 2.5 s: a channel that finds nothing for 30 s closes */

typedef enum { ANT_OFF, ANT_NO_KEY, ANT_RESETTING, ANT_SETUP, ANT_READY } ant_state_t;
/* OPENING: configuration commands going out. CLOSING: close, wait for the closed event, unassign. */
typedef enum { ANT_CH_CLOSED, ANT_CH_OPENING, ANT_CH_SEARCHING, ANT_CH_TRACKING, ANT_CH_CLOSING } ant_ch_state_t;

typedef struct { uint16_t num; uint8_t type, trans; } ant_id_t;     /* num 0, trans 0: any (pairing search) */

typedef struct {
    ant_ch_state_t st;
    ant_id_t want;               /* what the channel searches for */
    uint16_t period;             /* 1/32768 s, from the device profile */
    ant_id_t got;                /* the device found (extended data) */
    uint8_t step;                /* OPENING: next configuration command; CLOSING: 0 close to send, 1 close sent, 2 unassign */
    bool close_req;              /* closed while its command was in flight */
} ant_ch_t;

typedef struct {
    ant_state_t st;
    uint32_t session;
    uint8_t key[8];
    bool have_key;
    uint8_t setup_step;
    ant_ch_t ch[ANT_CHANNELS];
    bool waiting;
    uint8_t wait_id, wait_ch;
    uint32_t since_ms;           /* the command in flight, or the reset, went out */
    uint32_t stale, resets;      /* dropped late messages, resets after a timeout or error */
} ant_t;

typedef struct {
    ant_msg_t tx[2];
    int n_tx;
    bool data;                   /* a data page arrived on data_ch */
    uint8_t data_ch;
    ant_id_t data_id;            /* from the extended data; num 0 when the module did not add it */
    uint8_t page[8];
} ant_out_t;

void ant_init(ant_t *a, const uint8_t key[8] /* NULL: no key, ANT+ stays off */);
/* Power the module up (reset, key, channels) or down (all channels closed). */
void ant_power(ant_t *a, bool on, uint32_t now_ms, ant_out_t *out);
/* Ask for a channel; false when it is not closed. It opens once the module is ready. */
bool ant_open(ant_t *a, uint8_t ch, ant_id_t want, uint16_t period, uint32_t now_ms, ant_out_t *out);
void ant_close(ant_t *a, uint8_t ch, uint32_t now_ms, ant_out_t *out);
/* A message received in `session` (stamped by the HAL). */
void ant_rx(ant_t *a, uint32_t session, const ant_msg_t *m, uint32_t now_ms, ant_out_t *out);
void ant_tick(ant_t *a, uint32_t now_ms, ant_out_t *out);

#endif
