/* hal_wifi on the SiFli SDK's AIC8800 driver (customer/peripherals/wifi/aic8800d40-n, route 1: the driver's own lwIP
 * netif). The driver owns the supply pins (Kconfig AIC8800_RTOS_WIRELESS_PWR_*; DevKit: AW9523 P1_5 WF_PWREN and P1_4
 * WF_PWRKEY) and powers the chip at boot so the SDIO card enumerates; this thread brings the driver up once and then
 * powers the chip down. Later power-offs are the driver's PD action; power-ons re-enumerate the card first (below),
 * then the driver's OPEN action (FIRMWARE §8.3). Every wait is bounded, so a down is done within about 30 s even
 * when it lands in the middle of joining an AP.
 * Builds without the driver get the stubs at the end: no Wi-Fi. */
#include <rtthread.h>
#include <rtdevice.h>
#include <drivers/sdio.h>
#include "hal_wifi.h"

#ifdef AIC_WLAN_AIC8800D40N
#include "wifi.h"

/* SDK platform layer, declared in its private headers (wifi_port_priv.h, sdio_port.h, wifi_if.h, uapapi.h). */
extern int aicwf_sdio_drv_register(void);
extern void wifi_driver_init(void);
extern void wifi_driver_action(unsigned int act);
extern uint8_t GetWiFiInitStat(void);
extern int aic_wifi_init_mac(void);
extern int app_wlan_sta_start(uint8_t *ssid, uint8_t *pw, int timeout_ms);
extern int app_wlan_sta_stop(void);
extern void aicwf_sdio_reset_wifi(void), aicwf_sdio_pdn_wifi(void);
extern uint16_t g_runtime_chipid;
extern void sdio_free_cis(struct rt_sdio_function *func);
#define ACT_OPEN 0x01           /* AIC_DRIVER_REBOOT_OPEN: the driver up on an enumerated card */
#define ACT_PD 0x05             /* AIC_DIRVER_REBOOT_PD: driver down, then supply off */
#define CHIPID_NONE 0xFFFF      /* AICWF_CHIPID_UNMATCHED: set again by the driver's probe */

enum { OP_UP, OP_JOB, OP_DOWN };
typedef struct { uint8_t op, job; uint32_t gen, downs; } cmd_t;

static hal_wifi_ev_fn on_ev;
static struct rt_messagequeue mq;
static uint8_t mq_pool[8 * (sizeof(cmd_t) + sizeof(void *))];
static volatile uint32_t downs;     /* hal_wifi_down calls; a job started under another count is cut short */
static char ap_ssid[33], ap_pass[65];

/* The driver takes about 105 KB of buffers from the heap at start (its README §2.3), more than the SRAM heap has
 * next to our threads. With RT_USING_MEMHEAP_AS_HEAP, rt_malloc falls back to this PSRAM heap when SRAM is full. */
static __attribute__((section(".bss.l2_non_ret_bss_heap"))) uint8_t psram_heap[1024 * 1024];
static struct rt_memheap psram_memheap;
static int psram_heap_init(void)
{
    rt_err_t e = rt_memheap_init(&psram_memheap, "psram", psram_heap, sizeof psram_heap);
    return e == RT_EOK ? rt_memheap_add_to_sys(&psram_memheap) : e;   /* SiFli: rt_malloc skips heaps not added */
}
INIT_BOARD_EXPORT(psram_heap_init);

/* The driver's PU action cycles the supply but nothing makes the MMC core enumerate the card again: the next CMD52
 * goes to the old RCA of a chip that has been reset and times out (DevKit 2026-12-03). RT-Thread's detect thread
 * enumerates only when host->card is NULL and refuses to remove an SDIO card, so this drops the stale card itself
 * and asks for a new detect. The driver's probe runs again on the new card and rebinds its functions. A second SDIO
 * driver with the same ID only keeps the card pointer, which the AIC driver keeps private. */
static struct rt_mmcsd_card *wifi_card;
static struct rt_mmcsd_host *wifi_host;   /* kept when a re-enumeration fails, so the next power-on tries again */
static rt_int32_t card_probe(struct rt_mmcsd_card *c)
{
    wifi_card = c;
    wifi_host = c->host;
    return 0;
}
static rt_int32_t card_remove(struct rt_mmcsd_card *c) { return 0; }
static struct rt_sdio_device_id card_id = { 0x07, 0xc8a1, 0 };   /* the AIC driver's aic_sdio_ids for D80/D40 */
static struct rt_sdio_driver card_drv = { "openride_wifi", card_probe, card_remove, &card_id };

static bool reenumerate(void)
{
    struct rt_mmcsd_card *c = wifi_card;
    struct rt_mmcsd_host *h = wifi_host;
    if (!h || h->card != c) return false;                     /* never enumerated, or another card on the host */
    if (c) {
        for (int i = 1; i <= c->sdio_function_num; i++)
            if (c->sdio_function[i] && c->sdio_function[i]->irq_handler) sdio_detach_irq(c->sdio_function[i]);
        mmcsd_host_lock(h);
        sdio_unregister_card(c);
        for (int i = c->sdio_function_num; i >= 0; i--) {   /* function 0 last: the others' CIS lists end in its tuples */
            if (!c->sdio_function[i]) continue;
            sdio_free_cis(c->sdio_function[i]);
            rt_free(c->sdio_function[i]);
        }
        h->card = RT_NULL;
        rt_free(c);
        wifi_card = NULL;
        mmcsd_host_unlock(h);
    }
    g_runtime_chipid = CHIPID_NONE;
    aicwf_sdio_reset_wifi();                                  /* supply off, then on */
    mmcsd_change(h);
    for (int t = 0; (!wifi_card || g_runtime_chipid == CHIPID_NONE) && t < 5000; t += 100) rt_thread_mdelay(100);
    bool ok = wifi_card && g_runtime_chipid != CHIPID_NONE;
    if (!ok) {
        rt_kprintf("wifi: the card did not enumerate again\n");
        aicwf_sdio_pdn_wifi();
    }
    return ok;
}

static bool wait_stat(uint8_t want, uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += 200) {
        if (GetWiFiInitStat() == want) return true;
        rt_thread_mdelay(200);
    }
    return GetWiFiInitStat() == want;
}

/* Job bodies. Not written yet: which pack or ride file, where from or to, the accounts (FIRMWARE §8.3). */
static bool job_run(uint8_t job)
{
    const char *name = job == WIFI_JOB_MAP ? "map pack download" : job == WIFI_JOB_UPLOAD ? "ride upload" : "OTA";
    rt_kprintf("wifi: %s not written yet\n", name);
    return false;
}

static void worker(void *p)
{
    bool up = false, joined = false, opened = false;
    /* Once per boot: load the firmware, then power the chip down. The card may enumerate after this thread starts
     * (DevKit: about 5 s after); registration stays pending and the SDIO core runs the probe, which sets the chip ID.
     * Opening before that fails the chip match for good. */
    /* The SDK's 1 KB for these two overflowed on the first power-down (98 % and 95 %, DevKit 2026-12-03). The
     * driver reads them when it creates the threads. */
    extern uint32_t sdio_pwrctl_stack_size, cli_cmd_stack_size;
    sdio_pwrctl_stack_size = cli_cmd_stack_size = 2048;
    sdio_register_driver(&card_drv);
    aicwf_sdio_drv_register();
    for (int t = 0; g_runtime_chipid == CHIPID_NONE && t < 20000; t += 200) rt_thread_mdelay(200);
    wifi_driver_init();
    bool usable = wait_stat(1, 10000);
    if (usable) aic_wifi_init_mac();
    else rt_kprintf("wifi: driver did not start at boot\n");
    wifi_driver_action(ACT_PD);
    wait_stat(0, 5000);
    on_ev(HAL_WIFI_OFF, 0, 0, false);
    cmd_t c;
    for (;;) {
        if (rt_mq_recv(&mq, &c, sizeof c, RT_WAITING_FOREVER) != RT_EOK) continue;
        bool cut = c.downs != downs;
        switch (c.op) {
        case OP_UP:
            if (cut) break;                                       /* a down already follows */
            if (usable && reenumerate()) {
                wifi_driver_action(ACT_OPEN);
                opened = true;
                up = wait_stat(1, 10000);
            }
            on_ev(HAL_WIFI_UP, c.gen, 0, up);
            break;
        case OP_JOB: {
            bool ok = false;
            if (!cut && up && !joined) {
                if (!ap_ssid[0]) rt_kprintf("wifi: no access point set (wifi_ap)\n");
                else if (app_wlan_sta_start((uint8_t *)ap_ssid, (uint8_t *)(ap_pass[0] ? ap_pass : NULL), 15000) >= 0) joined = true;
                else rt_kprintf("wifi: could not join %s\n", ap_ssid);
            }
            if (!cut && joined && c.downs == downs) ok = job_run(c.job);
            on_ev(HAL_WIFI_DONE, c.gen, c.job, ok);
            break;
        }
        case OP_DOWN:
            if (joined) app_wlan_sta_stop();
            joined = false;
            if (opened) {                                         /* also after an OPEN that timed out */
                wifi_driver_action(ACT_PD);
                wait_stat(0, 5000);
            }
            up = opened = false;
            on_ev(HAL_WIFI_OFF, 0, 0, false);
            break;
        }
    }
}

static void send(uint8_t op, uint32_t gen, uint8_t job)
{
    cmd_t c = { op, job, gen, downs };
    if (rt_mq_send(&mq, &c, sizeof c) != RT_EOK) rt_kprintf("wifi: command queue full\n");
}

bool hal_wifi_open(hal_wifi_ev_fn fn)
{
    on_ev = fn;
    rt_mq_init(&mq, "wifi_hal", mq_pool, sizeof(cmd_t), sizeof mq_pool, RT_IPC_FLAG_FIFO);
    rt_thread_t t = rt_thread_create("wifi_hal", worker, NULL, 4096, 21, 10);
    return t && rt_thread_startup(t) == RT_EOK;
}

void hal_wifi_up(uint32_t gen) { send(OP_UP, gen, 0); }
void hal_wifi_job(uint32_t gen, uint8_t job) { send(OP_JOB, gen, job); }
void hal_wifi_down(void)
{
    downs++;
    send(OP_DOWN, 0, 0);
}

/* DevKit test (DEVKIT-TEST W1): `wifi_ap <ssid> [password]`, kept in RAM until reboot. Where the access points really
 * come from (App, settings in NOR) is not written. */
static int wifi_ap(int argc, char **argv)
{
    if (argc < 2) return -1;
    rt_strncpy(ap_ssid, argv[1], sizeof ap_ssid - 1);
    rt_strncpy(ap_pass, argc > 2 ? argv[2] : "", sizeof ap_pass - 1);
    return 0;
}
MSH_CMD_EXPORT(wifi_ap, set the Wi-Fi access point: wifi_ap ssid [password]);

#else

bool hal_wifi_open(hal_wifi_ev_fn fn) { return false; }
void hal_wifi_up(uint32_t gen) {}
void hal_wifi_job(uint32_t gen, uint8_t job) {}
void hal_wifi_down(void) {}

#endif
