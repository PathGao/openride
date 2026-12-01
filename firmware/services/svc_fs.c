/* fs thread (FIRMWARE §3.2 rule 3, §10): the only user of the data disk. Runs the storage state machine
 * (core/storage.c) and performs its actions: mount with DFS + elm FatFs, the DRAINING steps, the MSC ready flag.
 * Steps of DRAINING that belong to services not wired yet (transfers, map files, logs, AGENTS.md, GNSS)
 * are logged instead. */
#include <dfs_fs.h>
#include <string.h>
#include "svc.h"
#include "hal_block.h"
#include "hal_usb_msc.h"

#define FREE_MIN_BYTES (64u * 1024 * 1024)   /* under this READY is reported as full (threshold not decided yet) */
#define RIDE_CLOSE_MS 5000                  /* DRAINING waits this long for the ride to be saved, then goes on */

static storage_t st;
static bool mounted;
static uint32_t drain_since;

static void to_ui(rec_event_t e)
{
    svc_rec_event_t m = { e, st.drain };
    svc_post(SVC_UI, MSG_REC_EVENT, &m, sizeof m);
}

static void on_usb(hal_usb_event_t e) { uint8_t d = (uint8_t)e; svc_post(SVC_FS, MSG_USB, &d, 1); }

static void publish(void)
{
    svc_storage_view_t v = { st.state, false, 0 };
    struct statfs sfs;
    if (mounted && dfs_statfs("/", &sfs) == 0) {
        uint64_t free_b = (uint64_t)sfs.f_bfree * sfs.f_bsize;
        v.free_gb = (float)(free_b / 1e9);
        v.full = free_b < FREE_MIN_BYTES;
    }
    snap_publish(&svc_snap_storage, &v, sizeof v);
}

static void step(storage_event_t e);

static void do_mount(void)
{
    mounted = dfs_mount("sd0", "/", "elm", 0, 0) == 0;
    rt_kprintf("fs: mount %s\n", mounted ? "ok" : "failed");
    step(mounted ? STO_EV_MOUNT_OK : STO_EV_FAILED);
}

static void do_unmount(void)
{
    if (mounted) dfs_unmount("/");
    mounted = false;
}

/* FIRMWARE §10.2 DRAINING steps 1-4. The recording state machine saves an open ride (ui.md 3.2) and the rec
 * thread answers MSG_FS_RIDE_CLOSED; events arriving meanwhile go through the DRAINING row. */
static void drain_begin(void)
{
    publish();                                                   /* 1. DeviceStatus{USB_MODE} */
    rt_kprintf("fs: drain: cancel disk transfers, release map files (not wired)\n");   /* 2, 3 */
    drain_since = rt_tick_get_millisecond();
    to_ui(REC_EV_USB);                                           /* 4 */
}

/* Steps 5-6, once the ride is closed. */
static void drain_end(void)
{
    rt_kprintf("fs: drain: flush logs, write AGENTS.md, GNSS off (not wired)\n");
    hal_block_sync(HAL_PART_DATA);
    do_unmount();
    step(STO_EV_DRAINED);
}

static void apply(const storage_actions_t *a)
{
    if (a->unreachable) rt_kprintf("fs: unreachable event in state %d\n", st.state);
    if (a->msc_ready) hal_usb_msc_set_ready(true);
    if (a->msc_not_ready) hal_usb_msc_set_ready(false);
    if (a->msc_no_medium) hal_usb_msc_set_present(false);
    if (a->lose_disk || a->abort_drain || a->unmount) do_unmount();
    if (a->lose_disk || a->abort_drain) to_ui(REC_EV_STORAGE_FAIL);   /* stop the ride, keep what was written */
    if (a->scan) rt_kprintf("fs: scan unfinished activities and /.incoming (W7)\n");
    if (a->remount_checks) rt_kprintf("fs: reload layout, rescan maps, look in /firmware/ (W7)\n");
    /* power_on, power_off: the dev board's TF card has no power switch (SD NAND power is v0.1). reply: file
     * requests come with the transfer service. */
    if (a->sleep_rejected) rt_kprintf("fs: stay powered (ride open or request in flight)\n");
    publish();
    if (a->drain) drain_begin();
    else if (a->mount) do_mount();
}

static void step(storage_event_t e)
{
    storage_actions_t a;
    rec_state_t r = REC_IDLE;
    snap_read(&svc_snap_rec, &r, sizeof r);
    st.can_sleep = r == REC_IDLE;
    st.block_ok = hal_block_present(HAL_PART_DATA);
    storage_step(&st, e, &a);
    apply(&a);
}

void svc_fs(void *arg)
{
    bool present = hal_block_present(HAL_PART_DATA);
    storage_init(&st, present);
    rt_kprintf("fs: data disk %s, %u blocks\n", present ? "found" : "missing", (unsigned)hal_block_count(HAL_PART_DATA));
    publish();
    hal_usb_msc_start(on_usb);          /* the capacity is read here, so after the card is open */
    if (present) do_mount();
    svc_msg_t m;
    for (;;) {
        bool exported = st.state == STO_EXPORTED, draining = st.state == STO_DRAINING;
        bool got = svc_recv(SVC_FS, &m, exported || draining ? 200 : -1);
        if (got && m.type == MSG_FS_RIDE_CLOSED) {
            uint32_t d;
            memcpy(&d, m.data, sizeof d);
            if (storage_ride_closed_current(&st, d)) drain_end();
            else rt_kprintf("fs: ride closed for handoff %u, not the current one\n", (unsigned)d);
            continue;
        }
        if (draining && !got && rt_tick_get_millisecond() - drain_since > RIDE_CLOSE_MS) {
            rt_kprintf("fs: drain: ride not closed in %d ms, going on\n", RIDE_CLOSE_MS);
            drain_end();
            continue;
        }
        if (!got) {
            if (exported && hal_usb_msc_popup()) step(STO_EV_HOST_EJECT);   /* polled: CherryUSB has no eject callback */
            continue;
        }
        if (m.type == MSG_USB) {
            static const storage_event_t ev[] = { [HAL_USB_CONFIGURED] = STO_EV_USB_CONFIGURED,
                [HAL_USB_SUSPEND] = STO_EV_USB_SUSPEND, [HAL_USB_DISCONNECTED] = STO_EV_VBUS_OFF,
                [HAL_USB_EJECTED] = STO_EV_HOST_EJECT };
            step(ev[m.data[0]]);
        } else if (m.type == MSG_FS_SLEEP) step(STO_EV_SLEEP_REQ);
        else if (m.type == MSG_FS_WAKE) step(STO_EV_WAKE);
    }
}
