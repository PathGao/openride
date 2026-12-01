/* The app's side of the two firmware slots (core/boot.h, FIRMWARE §14): once every watched thread has run for 60 s,
 * the firmware on trial confirms itself in the boot record (OPENRIDE_BOOT_RECORD, two 4 KB sectors, one per copy).
 * Only on the 57 partition table; the loader that reads the record is not written yet. */
#include <rtthread.h>
#include <string.h>
#include "boot.h"
#include "port.h"
#ifdef OPENRIDE_BOOT_RECORD_START_ADDR
#include "drv_flash.h"

#define SECTOR 0x1000

void port_boot_confirm(void)
{
    boot_rec_t copy[2];
    for (int i = 0; i < 2; i++) rt_flash_read(OPENRIDE_BOOT_RECORD_START_ADDR + i * SECTOR, (uint8_t *)&copy[i], sizeof copy[i]);
    boot_rec_t r = boot_load(copy);
    boot_slot_t running = (uintptr_t)&port_boot_confirm >= OPENRIDE_SLOT_B_START_ADDR ? BOOT_SLOT_B : BOOT_SLOT_A;
    if (!boot_confirm(&r, running)) return;
    int i = boot_store(copy, &r);
    uint32_t at = OPENRIDE_BOOT_RECORD_START_ADDR + i * SECTOR;
    if (rt_flash_erase(at, SECTOR) == 0 && rt_flash_write(at, (const uint8_t *)&r, sizeof r) == (int)sizeof r)
        rt_kprintf("boot: slot %c confirmed\n", running == BOOT_SLOT_A ? 'A' : 'B');
}
#else
void port_boot_confirm(void) {}
#endif
