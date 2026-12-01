#include <string.h>
#include "check.h"
#include "frag.h"
#include "link.h"

static void hello_roundtrip(void)
{
    openride_link_PhoneMsg m = openride_link_PhoneMsg_init_zero, back;
    m.req = 7;
    m.which_body = openride_link_PhoneMsg_hello_tag;
    m.body.hello.link_version = 1;
    m.body.hello.platform = openride_link_Platform_PLATFORM_ANDROID;
    strcpy(m.body.hello.app_version, "app-0.1");
    m.body.hello.features_count = 2;
    m.body.hello.features[0] = openride_link_Feature_FEATURE_PHONE_MAP_PROVIDER;
    m.body.hello.features[1] = openride_link_Feature_FEATURE_PHONE_NAV_CONTROL;
    m.body.hello.max_message = 4096;
    uint8_t buf[256];
    size_t n;
    CHECK(link_encode_phone(&m, buf, sizeof buf, &n));
    CHECK(link_decode_phone(buf, n, &back));
    CHECK_EQ(back.req, 7);
    CHECK_EQ(back.which_body, openride_link_PhoneMsg_hello_tag);
    CHECK(!strcmp(back.body.hello.app_version, "app-0.1"));
    CHECK_EQ(back.body.hello.features_count, 2);
    CHECK_EQ(back.body.hello.features[1], openride_link_Feature_FEATURE_PHONE_NAV_CONTROL);
    CHECK_EQ(back.body.hello.max_message, 4096);
}

static void decode_garbage_fails(void)
{
    openride_link_PhoneMsg m;
    uint8_t junk[] = { 0x0a, 0xff, 0xff, 0xff };   /* length-delimited field longer than the buffer */
    CHECK(!link_decode_phone(junk, sizeof junk, &m));
}

/* PROTOCOL §6: with data = MTU-18 the whole chunk message is exactly MTU-4 (fits one fragment). */
static void chunk_fits_one_fragment(void)
{
    static const uint16_t mtus[] = { 23, 185, 247, 517 };
    for (size_t i = 0; i < sizeof mtus / sizeof mtus[0]; i++) {
        uint16_t mtu = mtus[i];
        openride_link_DeviceMsg m = openride_link_DeviceMsg_init_zero;
        m.which_body = openride_link_DeviceMsg_transfer_chunk_tag;
        m.body.transfer_chunk.xfer_id = 126;
        m.body.transfer_chunk.offset = 0xFFFFFFFFu;
        m.body.transfer_chunk.data.size = (pb_size_t)link_chunk_data_len(mtu);
        uint8_t buf[600];
        size_t n;
        CHECK(link_encode_device(&m, buf, sizeof buf, &n));
        CHECK(n <= mtu - 4u);
        if (mtu >= 185) CHECK_EQ(n, mtu - 4u);   /* below that the varints are shorter: MTU 23 gives 17 */
    }
    CHECK_EQ(link_chunk_data_len(247), 229);
}

static void max_phone_message_fits_frag_buffer(void)
{
    CHECK(openride_link_PhoneMsg_size <= FRAG_MAX_MESSAGE);
}

/* PROTOCOL §13.4 frame size, the same numbers as android FrameSizeTest: both panels, and the frame still covers the
 * screen at any rotation. */
static void frame_side(void)
{
    CHECK_EQ(link_map_frame_side(240, 320), 448);
    CHECK_EQ(link_map_frame_side(320, 480), 640);
    for (uint32_t w = 100; w <= 480; w += 20) {
        uint32_t s = link_map_frame_side(w, w * 3 / 2);
        CHECK(s % 16 == 0 && (double)s * s >= 1.21 * ((double)w * w + 2.25 * w * w) - 1);
    }
    openride_link_DeviceHello d = openride_link_DeviceHello_init_zero;
    link_hello_display(&d, 320, 480);
    CHECK(d.display_width == 320 && d.display_height == 480 && d.map_frame_max_bytes == 640u * 640u * 2u);
}

int main(void)
{
    RUN(hello_roundtrip);
    RUN(frame_side);
    RUN(decode_garbage_fails);
    RUN(chunk_fits_one_fragment);
    RUN(max_phone_message_fits_frag_buffer);
    return DONE();
}
