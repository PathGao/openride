/* core/boot: A/B slots, fallback after failed boots, and a boot record that survives a torn write (R3). */
#include <string.h>
#include "check.h"
#include "boot.h"

static boot_rec_t flash[2];

static void save(boot_rec_t r) { int i = boot_store(flash, &r); flash[i] = r; }
static boot_choice_t power_on(void)
{
    boot_rec_t r = boot_load(flash);
    boot_choice_t c = boot_decide(&r);
    if (c.record_changed) save(r);
    return c;
}

static void blank_flash_boots_a(void)
{
    memset(flash, 0xFF, sizeof flash);
    boot_choice_t c = power_on();
    CHECK_EQ(c.slot, BOOT_SLOT_A);
    CHECK(!c.rolled_back);
}

static void good_update_is_confirmed(void)
{
    memset(flash, 0xFF, sizeof flash);
    boot_rec_t r = boot_load(flash);
    CHECK(!boot_stage(&r, BOOT_SLOT_A));                       /* never the confirmed slot */
    CHECK(boot_stage(&r, BOOT_SLOT_B));
    save(r);
    CHECK_EQ(power_on().slot, BOOT_SLOT_B);
    r = boot_load(flash);
    CHECK(!boot_confirm(&r, BOOT_SLOT_A));
    CHECK(boot_confirm(&r, BOOT_SLOT_B));
    save(r);
    for (int i = 0; i < 5; i++) CHECK_EQ(power_on().slot, BOOT_SLOT_B);
}

/* The new firmware never confirms (crash, hang -> watchdog): after BOOT_TRIES starts the old one comes back. */
static void bad_update_falls_back(void)
{
    memset(flash, 0xFF, sizeof flash);
    boot_rec_t r = boot_load(flash);
    boot_stage(&r, BOOT_SLOT_B);
    save(r);
    for (int i = 0; i < BOOT_TRIES; i++) CHECK_EQ(power_on().slot, BOOT_SLOT_B);
    boot_choice_t c = power_on();
    CHECK(c.slot == BOOT_SLOT_A && c.rolled_back);
    c = power_on();
    CHECK(c.slot == BOOT_SLOT_A && !c.rolled_back);
    r = boot_load(flash);
    CHECK(!boot_confirm(&r, BOOT_SLOT_B));                     /* a late confirm of the dropped one does nothing */
}

/* Power cut while a copy is written: the other copy (one step older) is used. */
static void torn_write_keeps_older_copy(void)
{
    memset(flash, 0xFF, sizeof flash);
    boot_rec_t r = boot_load(flash);
    boot_stage(&r, BOOT_SLOT_B);
    save(r);                                                   /* copy with pending = B */
    r = boot_load(flash);
    boot_confirm(&r, BOOT_SLOT_B);
    int i = boot_store(flash, &r);
    flash[i] = r;
    ((uint8_t *)&flash[i])[5] ^= 0x40;                         /* half-written */
    boot_rec_t now = boot_load(flash);
    CHECK_EQ(now.active, BOOT_SLOT_A);
    CHECK_EQ(now.pending, BOOT_SLOT_B);
    /* and the next write goes over the torn copy, not the good one */
    boot_rec_t again = now;
    CHECK_EQ(boot_store(flash, &again), i);
}

int main(void)
{
    RUN(blank_flash_boots_a);
    RUN(good_update_is_confirmed);
    RUN(bad_update_falls_back);
    RUN(torn_write_keeps_older_copy);
    return DONE();
}
