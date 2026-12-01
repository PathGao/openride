/* hal_display on the dev board without a panel: every flushed rectangle goes to Tools/frame_viewer over the
 * CDC link (FIRMWARE §5.6, format in core/mirror.h). Frames are dropped while the viewer is not running. */
#include <rtthread.h>
#include "hal_display.h"
#include "mirror.h"
#include "port.h"

static uint32_t seq;

bool hal_display_init(uint16_t *w, uint16_t *h)
{
#ifdef OPENRIDE_MIRROR_320X480
    *w = 320, *h = 480;
#else
    *w = 240, *h = 320;
#endif
    port_usb_start();
    return true;
}

void hal_display_flush(int x, int y, int w, int h, const uint16_t *px, bool last)
{
    uint8_t hdr[MIRROR_HDR];
    mirror_rect_t r = { seq, (uint16_t)x, (uint16_t)y, (uint16_t)w, (uint16_t)h, MIRROR_RGB565, last ? MIRROR_LAST : 0,
                        (uint32_t)w * h * 2 };
    if (last) seq++;
    if (!port_cdc_open()) return;
    mirror_header(hdr, &r);
    port_cdc_write(hdr, sizeof hdr);
    port_cdc_write(px, r.len);
}

void hal_display_set_backlight(uint8_t pct) {}
void hal_display_sleep(bool sleep) {}
