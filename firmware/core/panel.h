/* Panels and their power-on sequences (FIRMWARE §5.1). The adapter board ties the panel-ID pin: low = 2.8" ST7789
 * 240x320 on the 8-bit 8080 bus, high = 3.5" ST7365 320x480 on the 16-bit 8080 bus (DESIGN「整机与外形」: one main
 * board, one adapter per panel). The port reads the pin once at boot, runs the table, and the UI lays out for w x h.
 *
 * Tables are byte lists of entries: cmd, n, n parameter bytes, delay after it in ms (0..255). The ST7789 values are
 * those of the SiFli SDK's ST7789_DBI driver (Apache-2.0); the ST7365 values are the sequence commonly used for the
 * ST7796S of the same family, because the ST7365 datasheet is not in hand: every value of it is to be checked against
 * that datasheet and the panel maker's code (FIRMWARE §19). Pure data and logic, no hardware. */
#ifndef OPENRIDE_PANEL_H
#define OPENRIDE_PANEL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *name;
    uint16_t w, h;
    uint8_t bus_bits;          /* 8080 data lines */
    uint32_t bus_hz;           /* write clock, chosen to keep its harmonics off B1I and L1 (FIRMWARE §11) */
    const uint8_t *init;
    size_t init_len;
} panel_t;

const panel_t *panel_by_id(bool id_pin_high);

typedef struct { uint8_t cmd, n, delay_ms; const uint8_t *p; } panel_cmd_t;
/* Next entry from *pos; false at the end or on a malformed table. */
bool panel_next(const panel_t *pn, size_t *pos, panel_cmd_t *out);

/* CASET and RASET parameters (4 bytes each) for the window x0..x1, y0..y1; false outside the panel. */
bool panel_window(const panel_t *pn, int x0, int y0, int x1, int y1, uint8_t caset[4], uint8_t raset[4]);

enum { PANEL_SLPIN = 0x10, PANEL_SLPOUT = 0x11, PANEL_DISPOFF = 0x28, PANEL_DISPON = 0x29, PANEL_CASET = 0x2A,
       PANEL_RASET = 0x2B, PANEL_RAMWR = 0x2C, PANEL_MADCTL = 0x36, PANEL_COLMOD = 0x3A };

#endif
