/* The five keys, FIRMWARE §4 hal_keys (K5: PA05, left side). Raw edges with a timestamp; long presses are timed by the UI.
 * Dev board without a panel: the PC keyboard through the screen mirror link. */
#ifndef OPENRIDE_HAL_KEYS_H
#define OPENRIDE_HAL_KEYS_H
#include <stdbool.h>
#include <stdint.h>

typedef void (*hal_key_fn)(int key /* 0..4 = K1..K5 */, bool down);
void hal_keys_init(hal_key_fn on_key);       /* on_key runs in a driver thread: post, do not block */

#endif
