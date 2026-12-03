/* hal_block: the data partition is the whole card, device "sd0", 512-byte blocks (FIRMWARE §10.1).
 *   SF32LB57 (product, DevKit-LCD-57): SD NAND on SDMMC1, 4-bit, through RT-Thread's mmcsd stack.
 *   SF32LB52 dev board (DevKit-LCD-A128R16): TF card on SPI1 through the SDK's spi_msd.
 * Either way the card clock is capped to 16 MHz after the card is opened: the SDK picks up to 48 MHz, and 24 or
 * 48 MHz hit BeiDou B1I (FIRMWARE §10.1). On 57 the code and settings live in the package's NOR flash, so the
 * card holds nothing but the data disk. */
#include <rtthread.h>
#include <rtdevice.h>
#include <dfs_fs.h>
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
 * close around each transfer, under the same lock as the mount: the MSC thread can still be inside a transfer
 * when the cable is pulled and the fs thread mounts. */
static struct rt_mutex lock;
static int lock_init(void) { return rt_mutex_init(&lock, "block", RT_IPC_FLAG_PRIO); }
INIT_PREV_EXPORT(lock_init);

/* Geometry is read every time: a card registered again after removal can reuse the freed device's address. */
static rt_device_t probe(void)
{
    rt_device_t d = find_card();
    struct rt_device_blk_geometry geo = { 0 };
    if (d) rt_device_control(d, RT_DEVICE_CTRL_BLK_GETGEOME, &geo);
    if (!d || geo.bytes_per_sector != 512 || !geo.sector_count) return sd = NULL;
    if (d != sd || geo.sector_count != blocks) {
        cap_clock(d);
        blocks = geo.sector_count;
        sd = d;
    }
    return sd;
}

static uint32_t locked_count(void)   /* 0 = no usable card */
{
    rt_mutex_take(&lock, RT_WAITING_FOREVER);
    uint32_t n = probe() ? blocks : 0;
    rt_mutex_release(&lock);
    return n;
}
bool hal_block_present(hal_part_t p) { return p == HAL_PART_DATA && locked_count(); }
uint32_t hal_block_count(hal_part_t p) { return p == HAL_PART_DATA ? locked_count() : 0; }

static int transfer(hal_part_t p, uint32_t lba, void *rd, const void *wr, uint32_t n)
{
    rt_mutex_take(&lock, RT_WAITING_FOREVER);
    rt_device_t d = p == HAL_PART_DATA ? probe() : NULL;
    int r = -1;
    if (d && lba < blocks && n <= blocks - lba && rt_device_open(d, RT_DEVICE_OFLAG_RDWR) == RT_EOK) {
        rt_size_t done = rd ? rt_device_read(d, lba, rd, n) : rt_device_write(d, lba, wr, n);
        rt_device_close(d);
        r = done == n ? 0 : -1;
    }
    rt_mutex_release(&lock);
    return r;
}

bool hal_block_mount(void)
{
    rt_mutex_take(&lock, RT_WAITING_FOREVER);
    bool ok = dfs_mount("sd0", "/", "elm", 0, 0) == 0;
    rt_mutex_release(&lock);
    return ok;
}

int hal_block_read(hal_part_t p, uint32_t lba, void *buf, uint32_t n) { return transfer(p, lba, buf, NULL, n); }
int hal_block_write(hal_part_t p, uint32_t lba, const void *buf, uint32_t n) { return transfer(p, lba, NULL, buf, n); }
int hal_block_sync(hal_part_t p)
{
    if (p != HAL_PART_DATA) return -1;
    rt_mutex_take(&lock, RT_WAITING_FOREVER);
    rt_device_t d = probe();
    int r = d ? (int)rt_device_control(d, RT_DEVICE_CTRL_BLK_SYNC, NULL) : -1;
    rt_mutex_release(&lock);
    return r;
}
