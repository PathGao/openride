#include "ant_msg.h"

size_t ant_msg_encode(const ant_msg_t *m, uint8_t *out, size_t cap)
{
    if (m->len > ANT_MAX_DATA || cap < (size_t)m->len + 4) return 0;
    out[0] = ANT_SYNC;
    out[1] = m->len;
    out[2] = m->id;
    uint8_t x = ANT_SYNC ^ m->len ^ m->id;
    for (int i = 0; i < m->len; i++) x ^= out[3 + i] = m->d[i];
    out[3 + m->len] = x;
    return (size_t)m->len + 4;
}

enum { ST_SYNC, ST_LEN, ST_ID, ST_DATA, ST_SUM };

bool ant_rx_byte(ant_rx_t *r, uint8_t b)
{
    switch (r->st) {
    case ST_SYNC:
        if (b == ANT_SYNC) { r->sum = b; r->st = ST_LEN; }
        return false;
    case ST_LEN:
        if (b > ANT_MAX_DATA) { r->bad++; r->st = b == ANT_SYNC ? ST_LEN : ST_SYNC; r->sum = ANT_SYNC; return false; }
        r->m.len = b; r->sum ^= b; r->st = ST_ID;
        return false;
    case ST_ID:
        r->m.id = b; r->sum ^= b; r->n = 0;
        r->st = r->m.len ? ST_DATA : ST_SUM;
        return false;
    case ST_DATA:
        r->m.d[r->n++] = b; r->sum ^= b;
        if (r->n == r->m.len) r->st = ST_SUM;
        return false;
    default:
        r->st = ST_SYNC;
        if (b != r->sum) { r->bad++; return false; }
        return true;
    }
}
