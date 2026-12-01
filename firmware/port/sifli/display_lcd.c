/* hal_display on the SF32LB52 dev board with a real ST7789 panel (KD028, 8080 8-bit), FIRMWARE §5.1. Off by default
 * (OPENRIDE_DISPLAY_LCD); the board's proj.conf must then select BSP_USING_LCD and
 * LCD_USING_ST7789_240x320_DBI. Uses the SDK's lcd device; its driver still runs the 8080 bus at the SDK's
 * 12 MHz, the 14.12 MHz of PROTOTYPE §4 is W10. Not tried on hardware. */
#include <rtthread.h>
#include <rtdevice.h>
#include "hal_display.h"

static rt_device_t lcd;

bool hal_display_init(uint16_t *w, uint16_t *h)
{
    *w = 240, *h = 320;
    lcd = rt_device_find("lcd");
    if (!lcd || rt_device_open(lcd, RT_DEVICE_OFLAG_RDWR) != RT_EOK) {
        lcd = NULL;
        return false;
    }
    uint16_t cf = RTGRAPHIC_PIXEL_FORMAT_RGB565;
    rt_device_control(lcd, RTGRAPHIC_CTRL_SET_BUF_FORMAT, &cf);
    return true;
}

void hal_display_flush(int x, int y, int w, int h, const uint16_t *px, bool last)
{
    if (!lcd) return;
    rt_graphix_ops(lcd)->set_window(x, y, x + w - 1, y + h - 1);
    rt_graphix_ops(lcd)->draw_rect((const char *)px, x, y, x + w - 1, y + h - 1);
}

void hal_display_set_backlight(uint8_t pct)
{
    if (!lcd) return;
    uint8_t v = pct;
    rt_device_control(lcd, RTGRAPHIC_CTRL_SET_BRIGHTNESS, &v);
}

void hal_display_sleep(bool sleep)
{
    if (lcd) rt_device_control(lcd, sleep ? RTGRAPHIC_CTRL_POWEROFF : RTGRAPHIC_CTRL_POWERON, NULL);
}
