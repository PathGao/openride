/* Pads of the board, from board_pins.def. */
#ifndef OPENRIDE_BOARD_PINS_H
#define OPENRIDE_BOARD_PINS_H
#include <stdbool.h>

#define PIN_TBD (-1)
typedef enum {
#define PIN(id, pad, note) BP_##id,
#include "board_pins.def"
#undef PIN
    BP_N
} board_pin_t;

int bp_pad(board_pin_t p);                 /* PIN_TBD when not assigned yet */
/* GPIO helpers; on a TBD pin they do nothing (reads give `dflt`) and log the name once. */
void bp_out(board_pin_t p, bool high);
bool bp_in(board_pin_t p, bool dflt);

#endif
