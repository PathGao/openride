/* Thread table, mailboxes and wdt_mon (FIRMWARE §3.2, §13). Priorities are the Q11 proposal: the BT stack
 * (6-10) above everything of ours except wdt_mon, sampling above computing above drawing. */
#include <string.h>
#include "svc.h"
#include "port.h"

snap_slot_t svc_snap_pos, svc_snap_sensor, svc_snap_storage, svc_snap_link, svc_snap_rec, svc_snap_ui, svc_snap_audio,
    svc_snap_power, svc_snap_radar, svc_snap_model, svc_snap_display, svc_snap_radio, svc_snap_gnss;

typedef struct {
    const char *name;
    void (*entry)(void *);
    uint8_t prio;
    uint16_t stack;
    bool periodic;         /* must report within limit_ms; event threads only when a message waited that long */
    uint16_t limit_ms;
} svc_def_t;

static const svc_def_t defs[SVC_N] = {
    [SVC_SENS]   = { "sens",   svc_sens,   11, 2048, true,  5000 },
    [SVC_GNSS]   = { "gnss",   svc_gnss,   12, 3072, true,  5000 },
    [SVC_FUSION] = { "fusion", svc_fusion, 13, 4096, true,  5000 },
    [SVC_BLE]    = { "ble",    svc_ble,    14, 4096, false, 5000 },
    [SVC_HUB]    = { "hub",    svc_hub,    14, 4096, true,  5000 },   /* MainMsg and a frame buffer on the stack when the list goes out */
    [SVC_SENSORS]= { "sensors",svc_sensors,15, 2048, true,  5000 },
    [SVC_NAV]    = { "nav",    svc_nav,    15, 3072, false, 5000 },
    [SVC_AUDIO]  = { "audio",  svc_audio,  16, 3072, false, 5000 },
    [SVC_REC]    = { "rec",    svc_rec,    16, 4096, true,  5000 },
    [SVC_MODEL]  = { "model",  svc_model,  16, 2048, true,  5000 },
    [SVC_FS]     = { "fs",     svc_fs,     17, 4096, false, 10000 },   /* room for a card sync */
    [SVC_UI]     = { "ui",     svc_ui,     18, 8192, true,  5000 },
    [SVC_LIGHT]  = { "light",  svc_light,  19, 3072, false, 5000 },
    [SVC_LOG]    = { "log",    svc_log,    26, 2048, false, 30000 },
    [SVC_WIFI]   = { "wifi",   svc_wifi,   20, 3072, true,  5000 },
};

#define DEPTH 8
#define DEPTH_LIGHT 24        /* the first cue step after boot posts up to CUE_MAX_LIGHT operations at once */
static struct rt_messagequeue mq[SVC_N];
#define SLOT (sizeof(svc_msg_t) + sizeof(void *))
static __attribute__((section(".bss.l2_non_ret_bss_mq"))) uint8_t mq_pool[(SVC_N - 1 + DEPTH_LIGHT / DEPTH) * DEPTH * SLOT];   /* 35 KB: PSRAM */
static volatile uint32_t alive_ms[SVC_N], queued_ms[SVC_N], dropped[SVC_N];   /* queued_ms: post into an empty queue */

bool svc_post(svc_id_t to, uint16_t type, const void *data, size_t len)
{
    svc_msg_t m;
    if (len > SVC_MSG_DATA) return false;
    m.type = type;
    m.len = (uint16_t)len;
    m.t_ms = rt_tick_get_millisecond();
    memcpy(m.data, data, len);
    if (rt_mq_send(&mq[to], &m, offsetof(svc_msg_t, data) + len) == RT_EOK) {
        if (mq[to].entry == 1) queued_ms[to] = m.t_ms;
        return true;
    }
    dropped[to]++;
    return false;
}

bool svc_recv(svc_id_t self, svc_msg_t *m, int32_t timeout_ms)
{
    alive_ms[self] = rt_tick_get_millisecond();
    rt_err_t r = rt_mq_recv(&mq[self], m, sizeof *m, timeout_ms < 0 ? RT_WAITING_FOREVER : rt_tick_from_millisecond(timeout_ms));
    alive_ms[self] = rt_tick_get_millisecond();
    return r == RT_EOK;
}

/* Feeds the watchdog only while every thread is fine. The SDK feeds from the idle hook by default, which
 * hides a deadlocked high-priority thread, so that hook is removed (FIRMWARE §13). */
static void wdt_mon(void *arg)
{
#ifdef RT_USING_WDT
    extern void rt_hw_watchdog_hook(int enable);
    extern void rt_hw_watchdog_pet(void);
    rt_hw_watchdog_hook(0);
#endif
    int healthy_s = 0;
    for (;;) {
        rt_thread_mdelay(1000);
        uint32_t now = rt_tick_get_millisecond();
        int stuck = -1;
        for (int i = 0; i < SVC_N && stuck < 0; i++) {
            bool late = now - alive_ms[i] > defs[i].limit_ms;
            /* An idle event thread is not late: it is late when the oldest message waited past the limit. */
            if (late && (defs[i].periodic || (mq[i].entry > 0 && now - queued_ms[i] > defs[i].limit_ms))) stuck = i;
        }
        if (stuck >= 0) {
            rt_kprintf("wdt_mon: %s stuck, queue %d, dropped %u\n", defs[stuck].name, (int)mq[stuck].entry,
                       (unsigned)dropped[stuck]);
            continue;              /* the crash dump to the raw partition comes with SD NAND (v0.1) */
        }
#ifdef RT_USING_WDT
        rt_hw_watchdog_pet();
#endif
        if (++healthy_s == 60) port_boot_confirm();   /* a firmware on trial keeps its slot (FIRMWARE §14, R3) */
    }
}

void svc_start(void)
{
    uint32_t now = rt_tick_get_millisecond();
    for (int i = 0, off = 0; i < SVC_N; i++) {
        alive_ms[i] = now;
        int n = (i == SVC_LIGHT ? DEPTH_LIGHT : DEPTH) * (int)SLOT;
        rt_mq_init(&mq[i], defs[i].name, mq_pool + off, sizeof(svc_msg_t), n, RT_IPC_FLAG_FIFO);
        off += n;
    }
    rt_thread_t t = rt_thread_create("wdt_mon", wdt_mon, NULL, 1024, 5, 10);
    if (t) rt_thread_startup(t);
    for (int i = 0; i < SVC_N; i++) {
        t = rt_thread_create(defs[i].name, defs[i].entry, NULL, defs[i].stack, defs[i].prio, 10);
        RT_ASSERT(t);
        rt_thread_startup(t);
    }
}

int main(void)
{
    rt_kprintf("openride firmware\n");
    svc_start();
    return 0;
}
