/* K5 press classification (ui.md §4): short, double, long; the short press waits only when a double is assigned. */
#include "check.h"
#include "key5.h"

static key5_t k;
static uint32_t now;
static key5_press_t got[8];
static int n;
static void step(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 10) { now += 10; key5_press_t p = key5_tick(&k, now); if (p) got[n++] = p; } }
static void edge(bool down, bool dbl) { key5_press_t p = key5_edge(&k, down, now, dbl); if (p) got[n++] = p; }
static void reset(void) { key5_init(&k); n = 0; now = 1000; }
static void press(uint32_t hold, bool dbl) { edge(true, dbl); step(hold); edge(false, dbl); }

static void short_without_double(void)
{
    reset();
    press(100, false);
    CHECK_EQ(n, 1);
    CHECK_EQ(got[0], KEY5_SHORT);                       /* at once, no wait */
}

static void short_waits_with_double(void)
{
    reset();
    press(100, true);
    CHECK_EQ(n, 0);
    step(290);
    CHECK_EQ(n, 0);
    step(30);
    CHECK_EQ(n, 1);
    CHECK_EQ(got[0], KEY5_SHORT);
}

static void double_press(void)
{
    reset();
    press(80, true);
    step(150);
    press(80, true);
    step(500);
    CHECK_EQ(n, 1);
    CHECK_EQ(got[0], KEY5_DOUBLE);                      /* no short before or after */
    reset();
    press(80, true);
    step(400);                                          /* too slow: two shorts */
    press(80, true);
    step(400);
    CHECK_EQ(n, 2);
    CHECK_EQ(got[0], KEY5_SHORT);
    CHECK_EQ(got[1], KEY5_SHORT);
    reset();
    press(80, true);
    step(100);
    edge(true, true);
    step(1000);                                         /* second press held: still one double, no long */
    edge(false, true);
    step(400);
    CHECK_EQ(n, 1);
    CHECK_EQ(got[0], KEY5_DOUBLE);
}

/* The second press comes 10 ms after the window, before the 20 ms tick fired the waiting short: both shorts count. */
static void late_second_press(void)
{
    reset();
    press(80, true);
    step(300);                                          /* the tick at exactly 300 ms does not fire */
    now += 10;
    edge(true, true);
    CHECK_EQ(n, 1);
    CHECK_EQ(got[0], KEY5_SHORT);
    step(80);
    edge(false, true);
    step(400);
    CHECK_EQ(n, 2);
    CHECK_EQ(got[1], KEY5_SHORT);
}

static void long_press(void)
{
    reset();
    edge(true, true);
    step(790);
    CHECK_EQ(n, 0);
    step(20);
    CHECK_EQ(n, 1);
    CHECK_EQ(got[0], KEY5_LONG);                        /* while held */
    step(2000);
    edge(false, true);
    step(500);
    CHECK_EQ(n, 1);                                     /* no short on release */
}

/* Released at 805 ms, before the next tick: still the long press, once. */
static void long_released_before_tick(void)
{
    reset();
    edge(true, true);
    step(790);                                          /* last tick at 790 ms held: nothing yet */
    CHECK_EQ(n, 0);
    now += 15;
    edge(false, true);
    step(500);
    CHECK_EQ(n, 1);
    CHECK_EQ(got[0], KEY5_LONG);
}

/* The press that woke the screen is swallowed by the UI: its release alone does nothing. */
static void lone_release(void)
{
    reset();
    edge(false, true);
    step(500);
    CHECK_EQ(n, 0);
}

int main(void)
{
    RUN(short_without_double); RUN(short_waits_with_double); RUN(double_press); RUN(late_second_press); RUN(long_press); RUN(long_released_before_tick); RUN(lone_release);
    return DONE();
}
