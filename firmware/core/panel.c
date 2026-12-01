#include "panel.h"

/* ST7789, 240x320 portrait: as SiFli-SDK customer/peripherals/display/ST7789_DBI/st7789_dbi.c LCD_Init. */
static const uint8_t st7789[] = {
    PANEL_SLPOUT, 0, 120,
    PANEL_MADCTL, 1, 0x40, 0,                                  /* the SDK's value; mirror flag to check on the panel */
    PANEL_COLMOD, 1, 0x05, 0,                                  /* 16 bit/pixel */
    0xB2, 5, 0x0C, 0x0C, 0x00, 0x33, 0x33, 0,                  /* porch */
    0xB7, 1, 0x56, 0,                                          /* gate */
    0xBB, 1, 0x20, 0,                                          /* VCOM */
    0xC0, 1, 0x20, 0,
    0xC2, 1, 0x01, 0,
    0xC3, 1, 0x0F, 0,
    0xC4, 1, 0x20, 0,
    0xC6, 1, 0x0F, 0,                                          /* 60 Hz */
    0xD0, 2, 0xA4, 0xA1, 0,
    0xD6, 1, 0xA1, 0,
    0xE0, 14, 0xF0, 0x00, 0x06, 0x06, 0x07, 0x05, 0x30, 0x44, 0x48, 0x38, 0x11, 0x10, 0x2E, 0x34, 0,
    0xE1, 14, 0xF0, 0x0A, 0x0E, 0x0D, 0x0B, 0x27, 0x2F, 0x44, 0x47, 0x35, 0x12, 0x12, 0x2C, 0x32, 0,
    0x35, 1, 0x00, 0,                                          /* TE on, V-blank only */
    0x20, 0, 0,                                                /* inversion off */
    PANEL_DISPON, 0, 20,
};

/* ST7365, 320x480 portrait, 16-bit bus: ST7796S-style sequence, TO CHECK against the ST7365 datasheet. */
static const uint8_t st7365[] = {
    0x01, 0, 120,                                              /* software reset */
    PANEL_SLPOUT, 0, 120,
    0xF0, 1, 0xC3, 0,                                          /* command set control: unlock part 1 */
    0xF0, 1, 0x96, 0,                                          /* part 2 */
    PANEL_MADCTL, 1, 0x48, 0,                                  /* column order mirrored, BGR: to check on the panel */
    PANEL_COLMOD, 1, 0x55, 0,                                  /* 16 bit/pixel on the bus and in RAM */
    0xB4, 1, 0x01, 0,                                          /* 1-dot inversion */
    0xB6, 3, 0x80, 0x02, 0x3B, 0,                              /* display function control */
    0xE8, 8, 0x40, 0x8A, 0x00, 0x00, 0x29, 0x19, 0xA5, 0x33, 0,
    0xC1, 1, 0x06, 0,
    0xC2, 1, 0xA7, 0,
    0xC5, 1, 0x18, 0,                                          /* VCOM */
    0xE0, 14, 0xF0, 0x09, 0x0B, 0x06, 0x04, 0x15, 0x2F, 0x54, 0x42, 0x3C, 0x17, 0x14, 0x18, 0x1B, 0,
    0xE1, 14, 0xE0, 0x09, 0x0B, 0x06, 0x04, 0x03, 0x2B, 0x43, 0x42, 0x3B, 0x16, 0x14, 0x17, 0x1B, 0,
    0xF0, 1, 0x3C, 0,                                          /* lock again */
    0xF0, 1, 0x69, 0,
    0x35, 1, 0x00, 0,                                          /* TE on */
    PANEL_DISPON, 0, 20,
};

/* 14.12 MHz (FIRMWARE §5.5, PROTOTYPE §4) is the 2.8" clock; the 3.5" panel uses the same until measured. */
static const panel_t panels[] = {
    { "ST7789 240x320", 240, 320, 8, 14120000, st7789, sizeof st7789 },
    { "ST7365 320x480", 320, 480, 16, 14120000, st7365, sizeof st7365 },
};

const panel_t *panel_by_id(bool id_pin_high) { return &panels[id_pin_high ? 1 : 0]; }

bool panel_next(const panel_t *pn, size_t *pos, panel_cmd_t *out)
{
    size_t i = *pos;
    if (i + 2 > pn->init_len) return false;
    uint8_t n = pn->init[i + 1];
    if (i + 3u + n > pn->init_len) return false;
    *out = (panel_cmd_t){ pn->init[i], n, pn->init[i + 2 + n], pn->init + i + 2 };
    *pos = i + 3u + n;
    return true;
}

static void be16(uint8_t *p, int a, int b) { p[0] = (uint8_t)(a >> 8); p[1] = (uint8_t)a; p[2] = (uint8_t)(b >> 8); p[3] = (uint8_t)b; }

bool panel_window(const panel_t *pn, int x0, int y0, int x1, int y1, uint8_t caset[4], uint8_t raset[4])
{
    if (x0 < 0 || y0 < 0 || x0 > x1 || y0 > y1 || x1 >= pn->w || y1 >= pn->h) return false;
    be16(caset, x0, x1);
    be16(raset, y0, y1);
    return true;
}
