#include "hub_wire.h"
#include <pb_decode.h>
#include <pb_encode.h>

static size_t wire(const pb_msgdesc_t *f, const void *m, uint8_t *out, size_t cap)
{
    uint8_t p[HUB_FRAME_MAX];
    pb_ostream_t s = pb_ostream_from_buffer(p, sizeof p);
    if (!pb_encode(&s, f, m)) return 0;
    return hub_frame_encode(HUB_FRAME_MSG, p, s.bytes_written, out, cap);
}

size_t hub_wire_main(const openride_hub_MainMsg *m, uint8_t *out, size_t cap) { return wire(openride_hub_MainMsg_fields, m, out, cap); }
size_t hub_wire_hub(const openride_hub_HubMsg *m, uint8_t *out, size_t cap) { return wire(openride_hub_HubMsg_fields, m, out, cap); }

bool hub_wire_read_main(const uint8_t *p, size_t n, openride_hub_MainMsg *m)
{
    pb_istream_t s = pb_istream_from_buffer(p, n);
    return pb_decode(&s, openride_hub_MainMsg_fields, m);
}

bool hub_wire_read_hub(const uint8_t *p, size_t n, openride_hub_HubMsg *m)
{
    pb_istream_t s = pb_istream_from_buffer(p, n);
    return pb_decode(&s, openride_hub_HubMsg_fields, m);
}
