/* Shared protocol vectors (proto/testdata/README.md, ANDROID §16): every file decodes with nanopb and encodes back to the
 * same bytes the App's protoc lite wrote, and the MTU-23 fragments reassemble to phone_route_part.bin.
 * argv[1] = proto/testdata. */
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "frag.h"
#include "link.h"

static const char *dir;

static size_t load(const char *name, uint8_t *buf, size_t cap)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) { printf("%s: cannot open\n", path); CHECK(0); return 0; }
    size_t n = fread(buf, 1, cap, f);
    fclose(f);
    return n;
}

static openride_link_PhoneMsg pm;
static openride_link_DeviceMsg dm;

/* Decode, check the body, encode again: the bytes must not change. */
static void roundtrip(const char *name, pb_size_t body)
{
    static uint8_t in[FRAG_MAX_MESSAGE], out[FRAG_MAX_MESSAGE];
    size_t n = load(name, in, sizeof in), m = 0;
    bool phone = !strncmp(name, "phone_", 6);
    bool ok = phone ? link_decode_phone(in, n, &pm) && link_encode_phone(&pm, out, sizeof out, &m)
                    : link_decode_device(in, n, &dm) && link_encode_device(&dm, out, sizeof out, &m);
    if (!ok || m != n || memcmp(in, out, n)) printf("  %s\n", name);
    CHECK(ok);
    CHECK_EQ(m, n);
    CHECK(!memcmp(in, out, n));
    CHECK_EQ(phone ? pm.which_body : dm.which_body, body);
}

static void messages(void)
{
    roundtrip("phone_hello.bin", openride_link_PhoneMsg_hello_tag);
    CHECK_EQ(pm.body.hello.features_count, 4);
    roundtrip("phone_time_sync.bin", openride_link_PhoneMsg_time_sync_tag);
    CHECK_EQ(pm.body.time_sync.tz_offset_min, -210);
    roundtrip("phone_route_part.bin", openride_link_PhoneMsg_route_part_tag);
    CHECK_EQ(pm.body.route_part.delta_lat_e6[3], -300000);
    CHECK(!strcmp(pm.body.route_part.maneuvers[0].road_name, "\xe6\x96\x87\xe4\xb8\x89\xe8\xb7\xaf"));   /* 文三路 */
    roundtrip("phone_nav_state.bin", openride_link_PhoneMsg_nav_state_tag);
    roundtrip("phone_transfer_begin_map_frame.bin", openride_link_PhoneMsg_transfer_begin_tag);
    roundtrip("phone_transfer_chunk.bin", openride_link_PhoneMsg_transfer_chunk_tag);
    CHECK_EQ(pm.body.transfer_chunk.offset, 4294967295u);
    CHECK_EQ(pm.body.transfer_chunk.data.size, 229);
    roundtrip("phone_set_settings.bin", openride_link_PhoneMsg_set_settings_tag);
    CHECK(pm.body.set_settings.changes.has_wheel_circumference_mm);
    CHECK_EQ(pm.body.set_settings.changes.wheel_circumference_mm, 0);
    roundtrip("device_hello.bin", openride_link_DeviceMsg_device_hello_tag);
    CHECK_EQ(dm.body.device_hello.display_height, 320);
    roundtrip("device_result_conflict.bin", openride_link_DeviceMsg_result_tag);
    roundtrip("device_live_data.bin", openride_link_DeviceMsg_live_data_tag);
    CHECK(dm.body.live_data.has_temperature_dc);
    CHECK_EQ(dm.body.live_data.temperature_dc, -55);
    roundtrip("device_location.bin", openride_link_DeviceMsg_device_location_tag);
}

static void fragments(void)
{
    static uint8_t hex[4096], whole[FRAG_MAX_MESSAGE];
    static frag_rx_t rx;
    size_t n = load("frag_route_part_mtu23.hex", hex, sizeof hex - 1), wn = load("phone_route_part.bin", whole, sizeof whole);
    hex[n] = 0;
    frag_rx_reset(&rx);
    int done = 0;
    for (char *line = strtok((char *)hex, "\n"); line; line = strtok(NULL, "\n")) {
        uint8_t f[247];
        size_t k = strlen(line) / 2;
        for (size_t i = 0; i < k; i++) { char b[3] = { line[2 * i], line[2 * i + 1], 0 }; f[i] = (uint8_t)strtoul(b, NULL, 16); }
        CHECK(k <= 23 - 3);
        const uint8_t *msg;
        size_t len;
        int r = frag_feed(&rx, f, k, &msg, &len);
        CHECK(r >= 0);
        if (r == 1) { done++; CHECK_EQ(len, wn); CHECK(!memcmp(msg, whole, wn)); }
    }
    CHECK_EQ(done, 1);
}

int main(int argc, char **argv)
{
    if (argc < 2) { printf("usage: test_vectors <proto/testdata>\n"); return 2; }
    dir = argv[1];
    RUN(messages);
    RUN(fragments);
    return DONE();
}
