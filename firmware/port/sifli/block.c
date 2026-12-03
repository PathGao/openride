/* hal_block: the data partition is the whole card, device "sd0", 512-byte blocks (FIRMWARE §10.1).
 *   SF32LB57 (product, DevKit-LCD-57): SD NAND on SDMMC1, 4-bit, through RT-Thread's mmcsd stack.
 *   SF32LB52 dev board (DevKit-LCD-A128R16): TF card on SPI1 through the SDK's spi_msd.
 * Either way the card clock is capped to 16 MHz after the card is opened: the SDK picks up to 48 MHz, and 24 or
 * 48 MHz hit BeiDou B1I (FIRMWARE §10.1). On 57 the code and settings live in the package's NOR flash, so the
 * card holds nothing but the data disk. */
#include <rtthread.h>
#include <rtdevice.h>
#include "hal_block.h"

#define CARD_HZ 16000000

static rt_device_t sd;
static uint32_t blocks;

#ifdef SOC_SF32LB52X
#include "spi_msd.h"
static rt_device_t find_card(void)
{
    extern int rt_spi_msd_init(void);
    if (!rt_device_find("sd0")) rt_spi_msd_init();
    return rt_device_find("sd0");
}

static void cap_clock(rt_device_t d)
{
    struct rt_spi_configuration cfg = { 0 };          /* as spi_msd.c configures it, only max_hz differs */
    cfg.data_width = 8;
    cfg.mode = RT_SPI_MASTER | RT_SPI_MODE_3 | RT_SPI_MSB;
    cfg.max_hz = CARD_HZ;
    cfg.frameMode = RT_SPI_MOTO;
    rt_spi_configure(((struct msd_device *)d)->spi_device, &cfg);
}
#else
#include "drivers/mmcsd_core.h"
static rt_device_t find_card(void) { return rt_device_find("sd0"); }   /* registered by mmcsd once the card answers */

/* The block device's user_data is RT-Thread's struct mmcsd_blk_device (sdio/block_dev.c, private), whose first member
 * is the card. Lowering freq_max keeps later re-inits at 16 MHz too. Not tried on hardware. */
static void cap_clock(rt_device_t d)
{
    struct rt_mmcsd_card *card = *(struct rt_mmcsd_card **)d->user_data;
    if (!card || !card->host) return;
    card->host->freq_max = CARD_HZ;
    mmcsd_host_lock(card->host);
    mmcsd_set_clock(card->host, CARD_HZ);
    mmcsd_host_unlock(card->host);
}
#endif

/* sd0 is registered STANDALONE: while it is open, dfs_mount's own open gets -RT_EBUSY. So presence, size and sync
 * use only find and control, which need no open; raw reads and writes (USB disk, file system unmounted) open and
 * close around each transfer. */
static rt_device_t probe(void)
{
    rt_device_t d = find_card();
    if (d != sd) {                     /* first sight, removed, or a new card registered after a swap */
        sd = NULL;
        struct rt_device_blk_geometry geo = { 0 };
        if (d) rt_device_control(d, RT_DEVICE_CTRL_BLK_GETGEOME, &geo);
        if (d && geo.bytes_per_sector == 512 && geo.sector_count) {
            cap_clock(d);
            blocks = geo.sector_count;
            sd = d;
        }
    }
    return sd;
}

bool hal_block_present(hal_part_t p) { return p == HAL_PART_DATA && probe(); }
uint32_t hal_block_count(hal_part_t p) { return p == HAL_PART_DATA && probe() ? blocks : 0; }

static uint32_t st[2][6];   /* DEBUG-TEMP */
static int transfer(hal_part_t p, uint32_t lba, void *rd, const void *wr, uint32_t n)
{
    rt_device_t d = p == HAL_PART_DATA ? probe() : NULL;
    if (!d || lba >= blocks || n > blocks - lba) return -1;
    uint32_t t0 = rt_tick_get_millisecond();   /* DEBUG-TEMP */
    if (rt_device_open(d, RT_DEVICE_OFLAG_RDWR) != RT_EOK) return -1;
    uint32_t t1 = rt_tick_get_millisecond();   /* DEBUG-TEMP */
    rt_size_t done = rd ? rt_device_read(d, lba, rd, n) : rt_device_write(d, lba, wr, n);
    uint32_t t2 = rt_tick_get_millisecond();   /* DEBUG-TEMP */
    rt_device_close(d);
    uint32_t t3 = rt_tick_get_millisecond();   /* DEBUG-TEMP */
    int w = rd ? 0 : 1;                                                                     /* DEBUG-TEMP */
    st[w][0]++; st[w][1] += n; st[w][2] += t1 - t0; st[w][3] += t2 - t1; st[w][4] += t3 - t2;   /* DEBUG-TEMP */
    if (t2 - t1 > st[w][5]) st[w][5] = t2 - t1;                                            /* DEBUG-TEMP */
    return done == n ? 0 : -1;
}
static int blk_stat(int argc, char **argv)   /* DEBUG-TEMP */
{
    for (int w = 0; w < 2; w++) rt_kprintf("%s calls %u blocks %u open %u ms io %u ms close %u ms max io %u ms\n",
        w ? "write" : "read", st[w][0], st[w][1], st[w][2], st[w][3], st[w][4], st[w][5]);
    rt_memset(st, 0, sizeof st);
    return 0;
}
MSH_CMD_EXPORT(blk_stat, DEBUG-TEMP block timing);

int hal_block_read(hal_part_t p, uint32_t lba, void *buf, uint32_t n) { return transfer(p, lba, buf, NULL, n); }
int hal_block_write(hal_part_t p, uint32_t lba, const void *buf, uint32_t n) { return transfer(p, lba, NULL, buf, n); }
int hal_block_sync(hal_part_t p)
{
    rt_device_t d = p == HAL_PART_DATA ? probe() : NULL;
    return d ? (int)rt_device_control(d, RT_DEVICE_CTRL_BLK_SYNC, NULL) : -1;
}
