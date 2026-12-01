#include "mirror.h"
#include <string.h>

static const uint8_t MAGIC[4] = { 'O', 'R', 'F', 'B' };

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, (uint16_t)v); put16(p + 2, (uint16_t)(v >> 16)); }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }

void mirror_header(uint8_t out[MIRROR_HDR], const mirror_rect_t *r)
{
    memcpy(out, MAGIC, 4);
    put32(out + 4, r->seq);
    put16(out + 8, r->x);
    put16(out + 10, r->y);
    put16(out + 12, r->w);
    put16(out + 14, r->h);
    out[16] = r->fmt;
    out[17] = r->flags;
    put32(out + 18, r->len);
}

void mirror_rx_init(mirror_rx_t *rx, uint8_t *buf, size_t cap)
{
    memset(rx, 0, sizeof *rx);
    rx->buf = buf;
    rx->cap = cap;
}

void mirror_rx_feed(mirror_rx_t *rx, const uint8_t *b, size_t n, mirror_rect_fn on_rect, void *ctx)
{
    while (n) {
        if (rx->in_payload) {
            size_t take = rx->r.len - rx->n < n ? rx->r.len - rx->n : n;
            memcpy(rx->buf + rx->n, b, take);
            rx->n += take;
            b += take;
            n -= take;
            if (rx->n == rx->r.len) {
                rx->in_payload = false;
                rx->n = 0;
                on_rect(ctx, &rx->r, rx->buf);
            }
            continue;
        }
        uint8_t c = *b++;
        n--;
        if (rx->n < 4 && c != MAGIC[rx->n]) {          /* resynchronise on the magic */
            rx->dropped += (uint32_t)rx->n + 1;
            rx->n = c == MAGIC[0];
            rx->dropped -= rx->n;
            continue;
        }
        rx->hdr[rx->n++] = c;
        if (rx->n < MIRROR_HDR) continue;
        const uint8_t *h = rx->hdr;
        rx->r = (mirror_rect_t){ get32(h + 4), get16(h + 8), get16(h + 10), get16(h + 12), get16(h + 14), h[16], h[17], get32(h + 18) };
        rx->n = 0;
        bool ok = rx->r.fmt == MIRROR_RGB565 && rx->r.len == (uint32_t)rx->r.w * rx->r.h * 2 && rx->r.len <= rx->cap;
        if (!ok) { rx->dropped += MIRROR_HDR; continue; }
        if (rx->r.len == 0) on_rect(ctx, &rx->r, rx->buf);
        else rx->in_payload = true;
    }
}

size_t mirror_in_encode(uint8_t *out, uint8_t type, const void *payload, uint8_t len)
{
    out[0] = type;
    out[1] = len;
    memcpy(out + 2, payload, len);
    return (size_t)len + 2;
}

void mirror_in_feed(mirror_in_t *in, const uint8_t *b, size_t n, mirror_in_fn on_packet, void *ctx)
{
    for (size_t i = 0; i < n; i++) {
        uint8_t c = b[i];
        if (in->stage == MIRROR_IN_WAIT_TYPE) {
            if (c != MIRROR_IN_KEY && c != MIRROR_IN_NMEA) continue;   /* unknown byte: skip to the next packet */
            in->type = c;
            in->stage = MIRROR_IN_WAIT_LEN;
            continue;
        }
        if (in->stage == MIRROR_IN_WAIT_LEN) {
            in->len = c;
            in->n = 0;
            in->stage = MIRROR_IN_BODY;
        } else {
            in->buf[in->n++] = c;
        }
        if (in->n == in->len) {
            in->stage = MIRROR_IN_WAIT_TYPE;
            on_packet(ctx, in->type, in->buf, in->len);
        }
    }
}
