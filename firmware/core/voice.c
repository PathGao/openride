#include "voice.h"
#include <string.h>

void voice_rx_reset(voice_rx_t *v) { v->state = VOICE_IDLE; v->n = 0; v->next_seq = 0; v->clip_id = 0; }

static voice_result_t drop(voice_rx_t *v) { voice_rx_reset(v); return VOICE_DROPPED; }

voice_result_t voice_rx_feed(voice_rx_t *v, const voice_msg_t *m)
{
    if (m->seq == 0) {                               /* a new clip, whatever was being collected */
        if (!m->clip_id) return v->state == VOICE_RECEIVING ? drop(v) : VOICE_DROPPED;
        v->state = VOICE_RECEIVING;
        v->clip_id = m->clip_id;
        v->codec = m->codec; v->purpose = m->purpose; v->duration_ms = m->duration_ms;
        v->n = 0;
        if (m->duration_ms > VOICE_MAX_MS) return drop(v);
    } else if (v->state != VOICE_RECEIVING) return VOICE_DROPPED;
    else if (m->clip_id != v->clip_id || m->seq != v->next_seq) return drop(v);
    if (m->len > VOICE_MAX_BYTES - v->n) return drop(v);
    memcpy(v->buf + v->n, m->data, m->len);
    v->n += (uint32_t)m->len;
    v->next_seq = m->seq + 1;
    if (!m->last) return VOICE_NONE;
    v->state = VOICE_IDLE;
    return VOICE_DONE;
}
