/* Snapshot publication, FIRMWARE §3.2 rule 2: copy with the scheduler locked (interrupts stay on). */
#include <rtthread.h>
#include <string.h>
#include "svc.h"

void snap_publish(snap_slot_t *slot, const void *src, size_t n)
{
    RT_ASSERT(n <= sizeof slot->b);
    rt_enter_critical();
    memcpy(slot->b, src, n);
    rt_exit_critical();
}

void snap_read(const snap_slot_t *slot, void *dst, size_t n)
{
    RT_ASSERT(n <= sizeof slot->b);
    rt_enter_critical();
    memcpy(dst, slot->b, n);
    rt_exit_critical();
}
