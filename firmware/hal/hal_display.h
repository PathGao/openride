/* Panel output, FIRMWARE §4 hal_display. Implementations: port/sifli/display_panel.c (SF32LB57: reads the panel-ID
 * pin and drives ST7789 240x320 or ST7365 320x480 over 8080, core/panel.h), port/sifli/display_lcd.c (SF32LB52 dev
 * board: the SDK's ST7789 driver), port/sifli/display_mirror.c (dev board without a panel: rectangles go to the PC
 * over USB CDC, size from Kconfig OPENRIDE_MIRROR_320X480). The simulator draws into an SDL window instead. */
#ifndef OPENRIDE_HAL_DISPLAY_H
#define OPENRIDE_HAL_DISPLAY_H
#include <stdbool.h>
#include <stdint.h>

/* Brings the panel up and says its size; the UI lays out for it (ui.md §1.1). False when there is no panel: the size
 * is still filled in (the default 240x320). */
bool hal_display_init(uint16_t *w, uint16_t *h);
/* Blocking: px (RGB565, w*h, row-major) may be reused when it returns. `last` ends a frame. */
void hal_display_flush(int x, int y, int w, int h, const uint16_t *px, bool last);
void hal_display_set_backlight(uint8_t pct);   /* 0..100 */
void hal_display_sleep(bool sleep);

#endif
