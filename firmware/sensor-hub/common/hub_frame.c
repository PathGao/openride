#include "hub_frame.h"
#include <string.h>

uint16_t hub_crc16(uint16_t crc, const uint8_t *d, size_t n)
{
    while (n--) {
        crc ^= (uint16_t)(*d++ << 8);
        for (int i = 0; i < 8; i++) crc = crc & 0x8000 ? (uint16_t)(crc << 1 ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

size_t hub_frame_encode(uint8_t type, const uint8_t *p, size_t n, uint8_t *out, size_t cap)
{
    if (n > HUB_FRAME_MAX || cap < n + HUB_FRAME_OVERHEAD) return 0;
    out[0] = HUB_SYNC0;
    out[1] = HUB_SYNC1;
    out[2] = type;
    out[3] = (uint8_t)n;
    out[4] = (uint8_t)(n >> 8);
    memcpy(out + 5, p, n);
    uint16_t c = hub_crc16(0xFFFF, out + 2, n + 3);
    out[5 + n] = (uint8_t)c;
    out[6 + n] = (uint8_t)(c >> 8);
    return n + HUB_FRAME_OVERHEAD;
}

enum { ST_SYNC0, ST_SYNC1, ST_TYPE, ST_LEN0, ST_LEN1, ST_DATA, ST_CRC0, ST_CRC1 };

void hub_rx_init(hub_rx_t *r) { memset(r, 0, sizeof *r); }

bool hub_rx_byte(hub_rx_t *r, uint8_t b)
{
    switch (r->st) {
    case ST_SYNC0: if (b == HUB_SYNC0) r->st = ST_SYNC1; return false;
    case ST_SYNC1: r->st = b == HUB_SYNC1 ? ST_TYPE : b == HUB_SYNC0 ? ST_SYNC1 : ST_SYNC0; return false;
    case ST_TYPE: r->type = b; r->crc = hub_crc16(0xFFFF, &b, 1); r->st = ST_LEN0; return false;
    case ST_LEN0: r->len = b; r->crc = hub_crc16(r->crc, &b, 1); r->st = ST_LEN1; return false;
    case ST_LEN1:
        r->len |= (uint16_t)(b << 8);
        r->crc = hub_crc16(r->crc, &b, 1);
        if (r->len > HUB_FRAME_MAX) { r->bad++; r->st = ST_SYNC0; return false; }
        r->n = 0;
        r->st = r->len ? ST_DATA : ST_CRC0;
        return false;
    case ST_DATA:
        r->buf[r->n++] = b;
        if (r->n == r->len) { r->crc = hub_crc16(r->crc, r->buf, r->len); r->st = ST_CRC0; }
        return false;
    case ST_CRC0: r->crc_lo = b; r->st = ST_CRC1; return false;
    default:
        r->st = ST_SYNC0;
        if ((uint16_t)(r->crc_lo | b << 8) != r->crc) { r->bad++; return false; }
        return true;
    }
}
