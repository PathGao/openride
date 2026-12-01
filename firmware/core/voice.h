/* VoiceClip receive slot, PROTOCOL §13.13 码表侧规则: one per connection, reset on disconnect (§10.4).
 * A clip is collected from seq 0 to the message with last; a gap, a wrong clip_id or going past 10 s / 24 KB drops
 * the whole clip. A new seq 0 drops the clip being collected and starts the new one. */
#ifndef OPENRIDE_VOICE_H
#define OPENRIDE_VOICE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VOICE_MAX_BYTES 24576u
#define VOICE_MAX_MS 10000u

typedef enum { VOICE_IDLE, VOICE_RECEIVING } voice_state_t;
typedef enum { VOICE_NONE, VOICE_DONE, VOICE_DROPPED } voice_result_t;

typedef struct {
    voice_state_t state;
    uint32_t clip_id, next_seq;
    uint8_t codec, purpose;          /* openride_link_AudioCodec, openride_link_VoicePurpose */
    uint32_t duration_ms;
    uint32_t n;
    uint8_t buf[VOICE_MAX_BYTES];
} voice_rx_t;

typedef struct {                     /* the fields of one VoiceClip message */
    uint32_t clip_id, seq;
    bool last;
    uint8_t codec, purpose;
    uint32_t duration_ms;
    const uint8_t *data;
    size_t len;
} voice_msg_t;

void voice_rx_reset(voice_rx_t *v);
/* VOICE_DONE: buf[0..n) with codec, purpose and duration_ms is a whole clip; the slot is idle again. */
voice_result_t voice_rx_feed(voice_rx_t *v, const voice_msg_t *m);

#endif
