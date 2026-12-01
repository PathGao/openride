/* core/panel: the ID pin picks the panel, and each power-on table, played into a model of the controller, leaves it
 * awake, showing, in 16-bit colour, with the waits the controllers need. */
#include "check.h"
#include "panel.h"

typedef struct { bool awake, on, unlocked; uint8_t colmod; int since_wake_ms, unlock_steps; bool early, bad_n; } model_t;

/* Parameter counts of the standard MIPI DCS commands both controllers share. */
static int dcs_n(uint8_t c)
{
    switch (c) {
    case 0x01: case PANEL_SLPIN: case PANEL_SLPOUT: case 0x20: case 0x21: case PANEL_DISPOFF: case PANEL_DISPON: return 0;
    case PANEL_MADCTL: case PANEL_COLMOD: case 0x35: return 1;
    case PANEL_CASET: case PANEL_RASET: return 4;
    default: return -1;
    }
}

static model_t play(const panel_t *pn)
{
    model_t m = { 0 };
    size_t pos = 0;
    panel_cmd_t c;
    while (panel_next(pn, &pos, &c)) {
        if (dcs_n(c.cmd) >= 0 && dcs_n(c.cmd) != c.n) m.bad_n = true;
        if (c.cmd == 0x01) { m = (model_t){ .bad_n = m.bad_n }; }
        if (c.cmd == PANEL_SLPOUT) { m.awake = true; m.since_wake_ms = 0; }
        else if (m.awake && m.since_wake_ms < 120) m.early = true;  /* ST7789/ST77xx: 120 ms after SLPOUT */
        if (c.cmd == PANEL_COLMOD) m.colmod = c.p[0];
        if (c.cmd == PANEL_DISPON) m.on = true;
        if (c.cmd == 0xF0) {                                         /* ST7365 command set control */
            if (c.p[0] == 0xC3 || c.p[0] == 0x96) m.unlock_steps++;
            if (c.p[0] == 0x3C || c.p[0] == 0x69) m.unlock_steps--;
        }
        m.since_wake_ms += c.delay_ms;
    }
    CHECK_EQ(pos, pn->init_len);                                     /* the table parses to its end */
    return m;
}

static void id_pin(void)
{
    const panel_t *a = panel_by_id(false), *b = panel_by_id(true);
    CHECK(a->w == 240 && a->h == 320 && a->bus_bits == 8);
    CHECK(b->w == 320 && b->h == 480 && b->bus_bits == 16);
}

static void tables(void)
{
    for (int i = 0; i < 2; i++) {
        model_t m = play(panel_by_id(i));
        CHECK(m.awake && m.on && !m.early && !m.bad_n);
        CHECK_EQ(m.colmod & 0x07, 0x05);                             /* RGB565 to the panel */
        CHECK_EQ(m.unlock_steps, 0);                                 /* every unlock locked again */
    }
}

static void malformed(void)
{
    static const uint8_t cut[] = { PANEL_SLPOUT, 0, 120, PANEL_COLMOD, 3, 0x55 };
    panel_t p = *panel_by_id(false);
    p.init = cut;
    p.init_len = sizeof cut;
    size_t pos = 0;
    panel_cmd_t c;
    CHECK(panel_next(&p, &pos, &c) && c.cmd == PANEL_SLPOUT);
    CHECK(!panel_next(&p, &pos, &c));
}

static void window(void)
{
    uint8_t ca[4], ra[4];
    const panel_t *b = panel_by_id(true);
    CHECK(panel_window(b, 0, 0, 319, 479, ca, ra));
    CHECK(ca[0] == 0 && ca[1] == 0 && ca[2] == 0x01 && ca[3] == 0x3F);
    CHECK(ra[2] == 0x01 && ra[3] == 0xDF);
    CHECK(!panel_window(b, 0, 0, 320, 10, ca, ra));
    CHECK(!panel_window(panel_by_id(false), 0, 300, 10, 320, ca, ra));
    CHECK(!panel_window(b, 5, 5, 4, 9, ca, ra));
}

int main(void)
{
    RUN(id_pin);
    RUN(tables);
    RUN(malformed);
    RUN(window);
    return DONE();
}
