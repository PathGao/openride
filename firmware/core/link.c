#include <math.h>
#include "link.h"
#include <pb_decode.h>
#include <pb_encode.h>

static bool enc(const pb_msgdesc_t *f, const void *m, uint8_t *buf, size_t cap, size_t *n)
{
    pb_ostream_t s = pb_ostream_from_buffer(buf, cap);
    if (!pb_encode(&s, f, m)) return false;
    *n = s.bytes_written;
    return true;
}

static bool dec(const pb_msgdesc_t *f, void *m, const uint8_t *buf, size_t n)
{
    pb_istream_t s = pb_istream_from_buffer(buf, n);
    return pb_decode(&s, f, m);
}

bool link_decode_phone(const uint8_t *b, size_t n, openride_link_PhoneMsg *o) { return dec(openride_link_PhoneMsg_fields, o, b, n); }
bool link_decode_device(const uint8_t *b, size_t n, openride_link_DeviceMsg *o) { return dec(openride_link_DeviceMsg_fields, o, b, n); }
bool link_encode_device(const openride_link_DeviceMsg *m, uint8_t *b, size_t c, size_t *n) { return enc(openride_link_DeviceMsg_fields, m, b, c, n); }
bool link_encode_phone(const openride_link_PhoneMsg *m, uint8_t *b, size_t c, size_t *n) { return enc(openride_link_PhoneMsg_fields, m, b, c, n); }

uint32_t link_map_frame_side(uint32_t w, uint32_t h)
{
    uint32_t side = (uint32_t)ceil(sqrt((double)w * w + (double)h * h) * 1.1);
    return (side + 15) / 16 * 16;
}

void link_hello_display(openride_link_DeviceHello *d, uint32_t w, uint32_t h)
{
    uint32_t s = link_map_frame_side(w, h);
    d->display_width = w;
    d->display_height = h;
    d->map_frame_max_bytes = s * s * 2;
}
