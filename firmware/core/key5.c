#include "key5.h"
#include <string.h>

void key5_init(key5_t *k) { memset(k, 0, sizeof *k); }

key5_press_t key5_edge(key5_t *k, bool down, uint32_t now, bool dbl)
{
    if (down) {
        if (k->down) return KEY5_NONE;                         /* host auto-repeat */
        bool late = k->pending && now - k->up_ms > KEY5_DOUBLE_MS;   /* the tick had not fired the waiting short yet */
        k->down = true; k->long_fired = false; k->down_ms = now;
        k->second = k->pending && !late;
        k->pending = false;
        return k->second ? KEY5_DOUBLE : late ? KEY5_SHORT : KEY5_NONE;
    }
    if (!k->down) return KEY5_NONE;
    k->down = false;
    if (k->second || k->long_fired) return KEY5_NONE;
    if (now - k->down_ms >= KEY5_LONG_MS) return KEY5_LONG;   /* released past 0.8 s before the tick saw it */
    if (!dbl) return KEY5_SHORT;
    k->pending = true;
    k->up_ms = now;
    return KEY5_NONE;
}

key5_press_t key5_tick(key5_t *k, uint32_t now)
{
    if (k->down && !k->second && !k->long_fired && now - k->down_ms >= KEY5_LONG_MS) { k->long_fired = true; return KEY5_LONG; }
    if (k->pending && now - k->up_ms > KEY5_DOUBLE_MS) { k->pending = false; return KEY5_SHORT; }
    return KEY5_NONE;
}
