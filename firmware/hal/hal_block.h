/* Block devices by partition, FIRMWARE §4 hal_block. Only the fs thread and the MSC callbacks use them;
 * on the dev board spi_msd's SPI bus lock serialises them, the lock of FIRMWARE §3.2 rule 3 comes with the raw
 * partitions (v0.1). Accesses outside the partition fail. */
#ifndef OPENRIDE_HAL_BLOCK_H
#define OPENRIDE_HAL_BLOCK_H
#include <stdbool.h>
#include <stdint.h>

typedef enum { HAL_PART_DATA, HAL_PART_COUNT } hal_part_t;   /* raw partitions are added with SD NAND (v0.1) */

bool hal_block_present(hal_part_t p);
uint32_t hal_block_count(hal_part_t p);        /* 512-byte blocks */
int hal_block_read(hal_part_t p, uint32_t lba, void *buf, uint32_t n);    /* 0 or -1 */
int hal_block_write(hal_part_t p, uint32_t lba, const void *buf, uint32_t n);
int hal_block_sync(hal_part_t p);

#endif
