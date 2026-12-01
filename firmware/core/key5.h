/* K5, the left custom key (ui.md §4): short, double and long press, each assigned a KeyAction in Settings.
 * A double press is recognised on the second press; when a double is assigned, a short press waits
 * KEY5_DOUBLE_MS after release to be sure it is not the first half of one. Without a double it fires at once. */
#ifndef OPENRIDE_KEY5_H
#define OPENRIDE_KEY5_H
#include <stdbool.h>
#include <stdint.h>

#define KEY5_LONG_MS 800      /* same as the other keys */
#define KEY5_DOUBLE_MS 300    /* ui.md §4 proposal */

typedef enum { KEY5_NONE, KEY5_SHORT, KEY5_DOUBLE, KEY5_LONG } key5_press_t;

typedef struct {
    bool down, long_fired, second;   /* second: this press already counted as the double */
    bool pending;                    /* a short press waiting to see whether a second one comes */
    uint32_t down_ms, up_ms;
} key5_t;

void key5_init(key5_t *k);
/* An edge; a release without a press (the press only woke the screen) is ignored. */
key5_press_t key5_edge(key5_t *k, bool down, uint32_t now_ms, bool double_assigned);
/* Long press while held, and the delayed short press. Call at least every 50 ms. A press that comes after the double
 * window but before the tick fired the waiting short returns that short from key5_edge. */
key5_press_t key5_tick(key5_t *k, uint32_t now_ms);

#endif
