/* DeviceStatus.color_scheme_now and the resend rule of PROTOCOL §13.2. */
#include <string.h>
#include "check.h"
#include "link.h"
#include "status.h"

static void scheme_now(void)
{
    CHECK_EQ(status_scheme_now(openride_link_ColorScheme_COLOR_SCHEME_AUTO, false), openride_link_ColorScheme_COLOR_SCHEME_DAY);
    CHECK_EQ(status_scheme_now(openride_link_ColorScheme_COLOR_SCHEME_AUTO, true), openride_link_ColorScheme_COLOR_SCHEME_NIGHT);
    CHECK_EQ(status_scheme_now(openride_link_ColorScheme_COLOR_SCHEME_DAY, true), openride_link_ColorScheme_COLOR_SCHEME_DAY);
    CHECK_EQ(status_scheme_now(openride_link_ColorScheme_COLOR_SCHEME_NIGHT, false), openride_link_ColorScheme_COLOR_SCHEME_NIGHT);
}

static void resend(void)
{
    status_t s = { 0 };
    openride_link_DeviceStatus d = openride_link_DeviceStatus_init_zero;
    d.battery_percent = 80; d.storage_free_bytes = 5ull << 30;
    d.color_scheme_now = openride_link_ColorScheme_COLOR_SCHEME_DAY;
    CHECK(status_changed(&s, &d));                           /* first one always */
    CHECK(!status_changed(&s, &d));
    d.storage_free_bytes -= 4096;                            /* under 1 MB */
    d.battery_mv = 3900;
    CHECK(!status_changed(&s, &d));
    d.color_scheme_now = openride_link_ColorScheme_COLOR_SCHEME_NIGHT;   /* dusk: the phone switches its map */
    CHECK(status_changed(&s, &d));
    CHECK(!status_changed(&s, &d));
    d.storage_free_bytes -= 2ull << 20;
    CHECK(status_changed(&s, &d));
    s.have = false;                                          /* reconnect */
    CHECK(status_changed(&s, &d));
    /* the field reaches the phone */
    openride_link_DeviceMsg m = openride_link_DeviceMsg_init_zero, back;
    m.which_body = openride_link_DeviceMsg_device_status_tag;
    m.body.device_status = d;
    uint8_t buf[128];
    size_t n;
    CHECK(link_encode_device(&m, buf, sizeof buf, &n) && link_decode_device(buf, n, &back));
    CHECK_EQ(back.body.device_status.color_scheme_now, openride_link_ColorScheme_COLOR_SCHEME_NIGHT);
}

int main(void)
{
    RUN(scheme_now); RUN(resend);
    return DONE();
}
