/* Screen mirror stream (FIRMWARE §5.6): rectangles survive any split and leading garbage; key and NMEA packets. */
#include <string.h>
#include "check.h"
#include "mirror.h"

static uint8_t stream[4096];
static size_t len;

static void put_rect(uint32_t seq, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t flags)
{
    mirror_rect_t r = { seq, x, y, w, h, MIRROR_RGB565, flags, (uint32_t)w * h * 2 };
    mirror_header(stream + len, &r);
    len += MIRROR_HDR;
    for (uint32_t i = 0; i < r.len; i++) stream[len++] = (uint8_t)(seq + i);
}

static mirror_rect_t got[8];
static uint8_t px0[64];
static int n_got;
static void on_rect(void *ctx, const mirror_rect_t *r, const uint8_t *px)
{
    if (n_got == 0) memcpy(px0, px, r->len < sizeof px0 ? r->len : sizeof px0);
    if (n_got < 8) got[n_got] = *r;
    n_got++;
}

static void any_split(void)
{
    len = 0;
    memcpy(stream, "xxORFxO", 7);            /* garbage, including a false start of the magic */
    len = 7;
    put_rect(7, 10, 20, 3, 2, 0);
    put_rect(8, 0, 0, 240, 1, MIRROR_LAST);
    for (size_t chunk = 1; chunk <= len; chunk = chunk * 3 + 1) {
        static uint8_t buf[1024];
        mirror_rx_t rx;
        mirror_rx_init(&rx, buf, sizeof buf);
        n_got = 0;
        for (size_t i = 0; i < len; i += chunk)
            mirror_rx_feed(&rx, stream + i, len - i < chunk ? len - i : chunk, on_rect, NULL);
        CHECK_EQ(n_got, 2);
        CHECK(got[0].seq == 7 && got[0].x == 10 && got[0].y == 20 && got[0].w == 3 && got[0].h == 2 && got[0].flags == 0);
        CHECK(got[1].seq == 8 && got[1].w == 240 && got[1].flags == MIRROR_LAST);
        CHECK(px0[0] == 7 && px0[11] == 18);
        CHECK_EQ(rx.dropped, 7);
    }
}

static void oversized_is_skipped(void)
{
    len = 0;
    put_rect(1, 0, 0, 16, 16, 0);                /* 512 bytes, buffer below holds 256 */
    put_rect(2, 0, 0, 2, 2, MIRROR_LAST);
    static uint8_t buf[256];
    mirror_rx_t rx;
    mirror_rx_init(&rx, buf, sizeof buf);
    n_got = 0;
    mirror_rx_feed(&rx, stream, len, on_rect, NULL);
    CHECK_EQ(n_got, 1);                          /* the payload bytes of #1 are scanned past as garbage */
    CHECK_EQ(got[0].seq, 2);
}

static uint8_t types[8], lens[8], first[8];
static int n_pk;
static void on_packet(void *ctx, uint8_t type, const uint8_t *p, uint8_t n)
{
    if (n_pk < 8) { types[n_pk] = type; lens[n_pk] = n; first[n_pk] = n ? p[0] : 0; }
    n_pk++;
}

static void input_packets(void)
{
    uint8_t b[64];
    size_t n = 0;
    b[n++] = 0x55;                               /* junk before the first packet */
    n += mirror_in_encode(b + n, MIRROR_IN_KEY, (uint8_t[]){ 3, 1 }, 2);
    n += mirror_in_encode(b + n, MIRROR_IN_NMEA, "$GPRMC", 6);
    n += mirror_in_encode(b + n, MIRROR_IN_KEY, (uint8_t[]){ 3, 0 }, 2);
    mirror_in_t in = { 0 };
    n_pk = 0;
    for (size_t i = 0; i < n; i++) mirror_in_feed(&in, b + i, 1, on_packet, NULL);
    CHECK_EQ(n_pk, 3);
    CHECK(types[0] == MIRROR_IN_KEY && lens[0] == 2 && first[0] == 3);
    CHECK(types[1] == MIRROR_IN_NMEA && lens[1] == 6 && first[1] == '$');
    CHECK(types[2] == MIRROR_IN_KEY);
}

int main(void)
{
    RUN(any_split);
    RUN(oversized_is_skipped);
    RUN(input_packets);
    return DONE();
}
