#include <stddef.h>
#include "boot.h"

static uint32_t crc32(const void *p, size_t n)
{
    const uint8_t *b = p;
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *b++;
        for (int i = 0; i < 8; i++) c = c & 1 ? c >> 1 ^ 0xEDB88320u : c >> 1;
    }
    return ~c;
}

static bool valid(const boot_rec_t *r)
{
    return r->magic == BOOT_MAGIC && r->crc == crc32(r, offsetof(boot_rec_t, crc)) && r->active < BOOT_SLOT_NONE &&
           r->pending <= BOOT_SLOT_NONE && r->pending != r->active;
}

boot_rec_t boot_load(const boot_rec_t copy[2])
{
    bool v0 = valid(&copy[0]), v1 = valid(&copy[1]);
    if (v0 && (!v1 || (int32_t)(copy[0].seq - copy[1].seq) > 0)) return copy[0];
    if (v1) return copy[1];
    return (boot_rec_t){ BOOT_MAGIC, 0, BOOT_SLOT_A, BOOT_SLOT_NONE, 0, 0, 0 };
}

int boot_store(const boot_rec_t copy[2], boot_rec_t *r)
{
    boot_rec_t cur = boot_load(copy);
    int keep = valid(&copy[1]) && cur.seq == copy[1].seq && cur.crc == copy[1].crc ? 1 : 0;
    r->magic = BOOT_MAGIC;
    r->seq = cur.seq + 1;
    r->pad = 0;
    r->crc = crc32(r, offsetof(boot_rec_t, crc));
    return valid(&copy[keep]) ? 1 - keep : keep;   /* the newer copy stays; an invalid one is free */
}

boot_choice_t boot_decide(boot_rec_t *r)
{
    if (r->pending == BOOT_SLOT_NONE) return (boot_choice_t){ (boot_slot_t)r->active, false, false };
    if (r->tries < BOOT_TRIES) {
        r->tries++;
        return (boot_choice_t){ (boot_slot_t)r->pending, true, false };
    }
    r->pending = BOOT_SLOT_NONE;
    r->tries = 0;
    return (boot_choice_t){ (boot_slot_t)r->active, true, true };
}

bool boot_confirm(boot_rec_t *r, boot_slot_t running)
{
    if (r->pending == BOOT_SLOT_NONE || running != r->pending) return false;
    r->active = (uint8_t)running;
    r->pending = BOOT_SLOT_NONE;
    r->tries = 0;
    return true;
}

bool boot_stage(boot_rec_t *r, boot_slot_t slot)
{
    if (slot >= BOOT_SLOT_NONE || slot == r->active) return false;
    r->pending = (uint8_t)slot;
    r->tries = 0;
    return true;
}
