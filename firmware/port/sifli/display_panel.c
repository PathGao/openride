/* hal_display on SF32LB57 (FIRMWARE §5.1): reads the panel-ID pin, then drives the panel itself through the LCDC HAL
 * over 8080, 8-bit for the ST7789 and 16-bit for the ST7365, with the power-on table of core/panel.c. The SDK's lcd
 * device is not used: it fixes one resolution at build time (drv_lcd.c reports LCD_HOR_RES_MAX). Not tried on
 * hardware; the pads are in board_pins.def. */
#include <rtthread.h>
#include <rtdevice.h>
#include "bf0_hal.h"
#include "drv_io.h"
#include "hal_display.h"
#include "panel.h"
#include "board_pins.h"

static LCDC_HandleTypeDef lcdc;
static const panel_t *pn;
static bool up;

static void mux(void)
{
    static const struct { board_pin_t pin; int func; } m[] = {
        { BP_LCD_CS, LCDC1_8080_CS }, { BP_LCD_WR, LCDC1_8080_WR }, { BP_LCD_RD, LCDC1_8080_RD },
        { BP_LCD_DC, LCDC1_8080_DC }, { BP_LCD_TE, LCDC1_8080_TE }, { BP_PANEL_RST, LCDC1_8080_RSTB },
    };
    for (unsigned i = 0; i < sizeof m / sizeof *m; i++)
        if (bp_pad(m[i].pin) != PIN_TBD) HAL_PIN_Set((int)(PAD_PA00 + bp_pad(m[i].pin)), (pin_function)m[i].func, PIN_NOPULL, 1);
    for (int d = 0; d < pn->bus_bits; d++)
        if (bp_pad((board_pin_t)(BP_LCD_D0 + d)) != PIN_TBD)
            HAL_PIN_Set((int)(PAD_PA00 + bp_pad((board_pin_t)(BP_LCD_D0 + d))), (pin_function)(LCDC1_8080_DIO0 + d), PIN_NOPULL, 1);
}

static void reg(uint8_t cmd, const uint8_t *p, uint32_t n) { HAL_LCDC_WriteU8Reg(&lcdc, cmd, (uint8_t *)p, n); }

bool hal_display_init(uint16_t *w, uint16_t *h)
{
    pn = panel_by_id(bp_in(BP_PANEL_ID, false));
    *w = pn->w, *h = pn->h;
    if (bp_pad(BP_LCD_WR) == PIN_TBD) { rt_kprintf("display: %s, pads not assigned, no output\n", pn->name); return false; }
    mux();
    lcdc.Instance = LCDC1;
    lcdc.Init.lcd_itf = pn->bus_bits == 16 ? LCDC_INTF_DBI_16BIT_B : LCDC_INTF_DBI_8BIT_B;
    lcdc.Init.freq = pn->bus_hz;
    lcdc.Init.color_mode = LCDC_PIXEL_FORMAT_RGB565;
    lcdc.Init.cfg.dbi.syn_mode = HAL_LCDC_SYNC_DISABLE;
    if (HAL_LCDC_Init(&lcdc) != HAL_OK) return false;
    HAL_LCDC_LayerSetFormat(&lcdc, HAL_LCDC_LAYER_DEFAULT, LCDC_PIXEL_FORMAT_RGB565);
    size_t pos = 0;
    panel_cmd_t c;
    while (panel_next(pn, &pos, &c)) {
        reg(c.cmd, c.p, c.n);
        if (c.delay_ms) rt_thread_mdelay(c.delay_ms);
    }
    up = true;
    rt_kprintf("display: %s\n", pn->name);
    return true;
}

void hal_display_flush(int x, int y, int w, int h, const uint16_t *px, bool last)
{
    uint8_t ca[4], ra[4];
    if (!up || !panel_window(pn, x, y, x + w - 1, y + h - 1, ca, ra)) return;
    reg(PANEL_CASET, ca, 4);
    reg(PANEL_RASET, ra, 4);
    HAL_LCDC_SetROIArea(&lcdc, (uint16_t)x, (uint16_t)y, (uint16_t)(x + w - 1), (uint16_t)(y + h - 1));
    HAL_LCDC_LayerSetData(&lcdc, HAL_LCDC_LAYER_DEFAULT, (uint8_t *)px, (uint16_t)x, (uint16_t)y, (uint16_t)(x + w - 1), (uint16_t)(y + h - 1));
    HAL_LCDC_SendLayerData2Reg(&lcdc, PANEL_RAMWR, 1);
}

/* Backlight: PWM on BP_PANEL_BL into the boost converter. The PWM channel follows the pad (pin matrix), so until the
 * pad is fixed only on/off is driven. */
void hal_display_set_backlight(uint8_t pct) { bp_out(BP_PANEL_BL, pct > 0); }

void hal_display_sleep(bool sleep)
{
    if (!up) return;
    reg(sleep ? PANEL_DISPOFF : PANEL_SLPOUT, NULL, 0);
    rt_thread_mdelay(sleep ? 20 : 120);
    reg(sleep ? PANEL_SLPIN : PANEL_DISPON, NULL, 0);
}
