/* Two firmware slots with automatic fallback (FIRMWARE §14, robustness R3). Slot A and slot B hold one firmware each
 * (ptab.json OPENRIDE_SLOT_*); the boot record says which one is confirmed and which one is on trial.
 *
 *   update written to the other slot    boot_stage: pending = that slot, tries = 0
 *   every boot (second-stage loader)    boot_decide: pending and tries < BOOT_TRIES -> tries + 1, start pending
 *                                                    pending and tries spent      -> pending dropped, start active
 *   new firmware healthy for 60 s       boot_confirm: active = pending, pending dropped
 * A firmware that hangs or crashes before confirming is reset by the watchdog and counts a try, so after BOOT_TRIES the
 * old one comes back by itself. The record is written as two alternating copies with a sequence number and a CRC, so a
 * power cut during a write leaves the older copy valid. Pure logic; the loader and the app read and write the copies. */
#ifndef OPENRIDE_BOOT_H
#define OPENRIDE_BOOT_H
#include <stdbool.h>
#include <stdint.h>

#define BOOT_TRIES 3
#define BOOT_MAGIC 0x4F52424Fu   /* "OBRO" */

typedef enum { BOOT_SLOT_A, BOOT_SLOT_B, BOOT_SLOT_NONE } boot_slot_t;

typedef struct {
    uint32_t magic, seq;
    uint8_t active, pending, tries, pad;
    uint32_t crc;                /* CRC-32 of the bytes before it */
} boot_rec_t;

/* The newer valid copy; a blank or torn flash gives slot A confirmed and nothing pending. */
boot_rec_t boot_load(const boot_rec_t copy[2]);
/* Index of the copy to overwrite with r (the older one), after stamping r with the next seq and its CRC. */
int boot_store(const boot_rec_t copy[2], boot_rec_t *r);

typedef struct { boot_slot_t slot; bool record_changed, rolled_back; } boot_choice_t;
boot_choice_t boot_decide(boot_rec_t *r);
/* False when nothing changes (no trial, or `running` is not the slot on trial). */
bool boot_confirm(boot_rec_t *r, boot_slot_t running);
/* False when `slot` is the confirmed one (never overwrite the fallback). */
bool boot_stage(boot_rec_t *r, boot_slot_t slot);

#endif
