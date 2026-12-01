#include <rtthread.h>
#include <rtdevice.h>
#include "board_pins.h"

static const struct { const char *name; int pad; } pins[BP_N] = {
#define PIN(id, pad, note) [BP_##id] = { #id, pad },
#include "board_pins.def"
#undef PIN
};
static uint32_t logged[(BP_N + 31) / 32];

int bp_pad(board_pin_t p) { return pins[p].pad; }

static bool tbd(board_pin_t p)
{
    if (pins[p].pad != PIN_TBD) return false;
    if (!(logged[p / 32] >> (p % 32) & 1)) { logged[p / 32] |= 1u << (p % 32); rt_kprintf("pins: %s not assigned yet\n", pins[p].name); }
    return true;
}

void bp_out(board_pin_t p, bool high)
{
    if (tbd(p)) return;
    rt_pin_mode(pins[p].pad, PIN_MODE_OUTPUT);
    rt_pin_write(pins[p].pad, high ? PIN_HIGH : PIN_LOW);
}

bool bp_in(board_pin_t p, bool dflt)
{
    if (tbd(p)) return dflt;
    rt_pin_mode(pins[p].pad, PIN_MODE_INPUT);
    return rt_pin_read(pins[p].pad) == PIN_HIGH;
}
