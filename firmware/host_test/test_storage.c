/* FIRMWARE §10.2 存储状态 × 事件, every cell, plus the interleavings of §16. */
#include "check.h"
#include "storage.h"

static storage_t st;
static storage_actions_t a;
static bool msc_ready;              /* what the MSC patch would answer to the computer */

static storage_state_t ev(storage_event_t e)
{
    storage_step(&st, e, &a);
    if (a.msc_ready) msc_ready = true;
    if (a.msc_not_ready || a.lose_disk || a.drain) msc_ready = false;
    return st.state;
}
static void in(storage_state_t s) { storage_init(&st, true); st.state = s; st.can_sleep = true; st.block_ok = true; msc_ready = s == STO_EXPORTED; }
static bool same(storage_state_t s, storage_event_t e) { in(s); return ev(e) == s; }

static void row_no_medium(void)
{
    storage_init(&st, false);
    CHECK_EQ(st.state, STO_NO_MEDIUM);
    in(STO_NO_MEDIUM);
    ev(STO_EV_MOUNT_OK); CHECK(a.unreachable);
    ev(STO_EV_FAILED); CHECK(a.unreachable);
    ev(STO_EV_DRAINED); CHECK(a.unreachable);
    CHECK(ev(STO_EV_USB_CONFIGURED) == STO_NO_MEDIUM && a.msc_no_medium && !msc_ready);
    CHECK(same(STO_NO_MEDIUM, STO_EV_HOST_EJECT) && !a.unreachable);
    CHECK(same(STO_NO_MEDIUM, STO_EV_VBUS_OFF));
    CHECK(same(STO_NO_MEDIUM, STO_EV_USB_SUSPEND));
    CHECK(same(STO_NO_MEDIUM, STO_EV_SLEEP_REQ) && !a.power_off);
    CHECK(same(STO_NO_MEDIUM, STO_EV_WAKE) && a.reply == STO_REPLY_NO_STORAGE);
}

static void row_mounting(void)
{
    storage_init(&st, true);
    CHECK_EQ(st.state, STO_MOUNTING);
    in(STO_MOUNTING);
    CHECK(ev(STO_EV_MOUNT_OK) == STO_READY && a.scan);
    in(STO_MOUNTING);
    CHECK(ev(STO_EV_FAILED) == STO_UNREADABLE);
    in(STO_MOUNTING);
    CHECK(ev(STO_EV_USB_CONFIGURED) == STO_MOUNTING && st.pending_export);
    CHECK(ev(STO_EV_MOUNT_OK) == STO_DRAINING && a.scan && a.drain && !st.pending_export);
    in(STO_MOUNTING);
    ev(STO_EV_DRAINED); CHECK(a.unreachable);
    CHECK(same(STO_MOUNTING, STO_EV_HOST_EJECT));
    in(STO_MOUNTING);
    ev(STO_EV_USB_CONFIGURED);
    CHECK(ev(STO_EV_VBUS_OFF) == STO_MOUNTING && !st.pending_export);
    CHECK(ev(STO_EV_MOUNT_OK) == STO_READY);
    CHECK(same(STO_MOUNTING, STO_EV_USB_SUSPEND));
    in(STO_MOUNTING);
    CHECK(ev(STO_EV_SLEEP_REQ) == STO_MOUNTING && st.pending_sleep && !a.power_off);
    CHECK(ev(STO_EV_MOUNT_OK) == STO_POWERED_OFF && a.unmount && a.power_off);   /* 挂载完再断 */
    CHECK(same(STO_MOUNTING, STO_EV_WAKE) && a.reply == STO_REPLY_QUEUE);
}

static void row_ready(void)
{
    in(STO_READY);
    ev(STO_EV_MOUNT_OK); CHECK(a.unreachable);
    ev(STO_EV_DRAINED); CHECK(a.unreachable);
    ev(STO_EV_HOST_EJECT); CHECK(a.unreachable);
    CHECK(ev(STO_EV_FAILED) == STO_UNREADABLE && a.lose_disk);
    in(STO_READY);
    CHECK(ev(STO_EV_USB_CONFIGURED) == STO_DRAINING && a.drain && !msc_ready);
    CHECK(same(STO_READY, STO_EV_VBUS_OFF));     /* a power bank: keep recording */
    CHECK(same(STO_READY, STO_EV_USB_SUSPEND));
    in(STO_READY);
    CHECK(ev(STO_EV_SLEEP_REQ) == STO_POWERED_OFF && a.unmount && a.power_off);
    in(STO_READY);
    st.can_sleep = false;                        /* paused ride: the FIT file is still open */
    CHECK(ev(STO_EV_SLEEP_REQ) == STO_READY && a.sleep_rejected && !a.power_off);
    CHECK(same(STO_READY, STO_EV_WAKE) && a.reply == STO_REPLY_OK);
}

static void row_unreadable(void)
{
    in(STO_UNREADABLE);
    ev(STO_EV_MOUNT_OK); CHECK(a.unreachable);
    ev(STO_EV_DRAINED); CHECK(a.unreachable);
    CHECK(same(STO_UNREADABLE, STO_EV_FAILED) && !a.unreachable);
    in(STO_UNREADABLE);
    CHECK(ev(STO_EV_USB_CONFIGURED) == STO_EXPORTED && msc_ready);   /* the computer may format it */
    in(STO_UNREADABLE);
    st.block_ok = false;
    CHECK(ev(STO_EV_USB_CONFIGURED) == STO_UNREADABLE && a.msc_no_medium && !msc_ready);
    CHECK(same(STO_UNREADABLE, STO_EV_HOST_EJECT));
    CHECK(same(STO_UNREADABLE, STO_EV_VBUS_OFF));
    CHECK(same(STO_UNREADABLE, STO_EV_USB_SUSPEND));
    CHECK(same(STO_UNREADABLE, STO_EV_SLEEP_REQ) && a.power_off && !a.unmount);
    CHECK(same(STO_UNREADABLE, STO_EV_WAKE) && a.reply == STO_REPLY_NO_STORAGE);
}

static void row_powered_off(void)
{
    in(STO_POWERED_OFF);
    ev(STO_EV_MOUNT_OK); CHECK(a.unreachable);
    ev(STO_EV_FAILED); CHECK(a.unreachable);
    ev(STO_EV_DRAINED); CHECK(a.unreachable);
    CHECK(ev(STO_EV_USB_CONFIGURED) == STO_MOUNTING && a.power_on && a.mount && st.pending_export);
    CHECK(ev(STO_EV_MOUNT_OK) == STO_DRAINING);
    CHECK(same(STO_POWERED_OFF, STO_EV_HOST_EJECT));
    CHECK(same(STO_POWERED_OFF, STO_EV_VBUS_OFF));
    CHECK(same(STO_POWERED_OFF, STO_EV_USB_SUSPEND));
    CHECK(same(STO_POWERED_OFF, STO_EV_SLEEP_REQ) && !a.power_off);
    in(STO_POWERED_OFF);
    CHECK(ev(STO_EV_WAKE) == STO_MOUNTING && a.power_on && a.mount && a.reply == STO_REPLY_QUEUE);
}

static void row_draining(void)
{
    in(STO_DRAINING);
    ev(STO_EV_MOUNT_OK); CHECK(a.unreachable);
    CHECK(ev(STO_EV_FAILED) == STO_EXPORTED && a.abort_drain && msc_ready);        /* the computer formats it */
    in(STO_DRAINING);
    st.block_ok = false;
    CHECK(ev(STO_EV_FAILED) == STO_UNREADABLE && a.abort_drain && a.msc_no_medium && !msc_ready);
    in(STO_DRAINING);
    ev(STO_EV_VBUS_OFF);
    CHECK(ev(STO_EV_FAILED) == STO_UNREADABLE && !msc_ready && !st.host_left);    /* nobody to hand it to */
    CHECK(same(STO_DRAINING, STO_EV_USB_CONFIGURED) && !a.unreachable);
    in(STO_DRAINING);
    CHECK(ev(STO_EV_DRAINED) == STO_EXPORTED && msc_ready);
    in(STO_DRAINING);
    CHECK(ev(STO_EV_HOST_EJECT) == STO_DRAINING && st.host_left);
    in(STO_DRAINING);
    CHECK(ev(STO_EV_VBUS_OFF) == STO_DRAINING && st.host_left);
    CHECK(same(STO_DRAINING, STO_EV_USB_SUSPEND));
    CHECK(same(STO_DRAINING, STO_EV_SLEEP_REQ) && a.sleep_rejected);
    CHECK(same(STO_DRAINING, STO_EV_WAKE) && a.reply == STO_REPLY_BUSY);
}

static void row_exported(void)
{
    in(STO_EXPORTED);
    ev(STO_EV_MOUNT_OK); CHECK(a.unreachable);
    ev(STO_EV_DRAINED); CHECK(a.unreachable);
    CHECK(same(STO_EXPORTED, STO_EV_FAILED) && msc_ready);
    CHECK(same(STO_EXPORTED, STO_EV_USB_CONFIGURED) && msc_ready);
    in(STO_EXPORTED);
    CHECK(ev(STO_EV_HOST_EJECT) == STO_REMOUNTING && a.mount && !msc_ready);
    in(STO_EXPORTED);
    CHECK(ev(STO_EV_VBUS_OFF) == STO_REMOUNTING && a.mount && !msc_ready);
    CHECK(same(STO_EXPORTED, STO_EV_USB_SUSPEND) && msc_ready);   /* computer asleep: keep the disk exported */
    CHECK(same(STO_EXPORTED, STO_EV_SLEEP_REQ) && a.sleep_rejected);
    CHECK(same(STO_EXPORTED, STO_EV_WAKE) && a.reply == STO_REPLY_BUSY);
}

static void row_remounting(void)
{
    in(STO_REMOUNTING);
    CHECK(ev(STO_EV_MOUNT_OK) == STO_READY && a.remount_checks);
    in(STO_REMOUNTING);
    CHECK(ev(STO_EV_FAILED) == STO_UNREADABLE);
    in(STO_REMOUNTING);
    ev(STO_EV_DRAINED); CHECK(a.unreachable);
    CHECK(same(STO_REMOUNTING, STO_EV_HOST_EJECT));
    in(STO_REMOUNTING);
    ev(STO_EV_USB_CONFIGURED);
    CHECK(ev(STO_EV_VBUS_OFF) == STO_REMOUNTING && !st.pending_export);
    CHECK(same(STO_REMOUNTING, STO_EV_USB_SUSPEND));
    CHECK(same(STO_REMOUNTING, STO_EV_SLEEP_REQ) && a.sleep_rejected);
    CHECK(same(STO_REMOUNTING, STO_EV_WAKE) && a.reply == STO_REPLY_BUSY);
}

/* The computer re-enumerates while the disk is still being mounted back: the edge event is kept. */
static void configured_during_remount(void)
{
    in(STO_EXPORTED);
    ev(STO_EV_HOST_EJECT);
    ev(STO_EV_USB_CONFIGURED);
    CHECK_EQ(st.state, STO_REMOUNTING);
    CHECK(ev(STO_EV_MOUNT_OK) == STO_DRAINING && a.remount_checks && a.drain);
    CHECK(ev(STO_EV_DRAINED) == STO_EXPORTED && msc_ready);
    /* same edge, but the remount fails: export the raw disk rather than drop it */
    in(STO_REMOUNTING);
    ev(STO_EV_USB_CONFIGURED);
    CHECK(ev(STO_EV_FAILED) == STO_EXPORTED && msc_ready && !st.pending_export);
}

static void unplugged_while_draining(void)
{
    in(STO_READY);
    ev(STO_EV_USB_CONFIGURED);
    ev(STO_EV_VBUS_OFF);
    CHECK(ev(STO_EV_DRAINED) == STO_REMOUNTING && a.mount && !msc_ready && !st.host_left);
    CHECK(ev(STO_EV_MOUNT_OK) == STO_READY);
}

static void io_error_while_draining(void)
{
    in(STO_READY);
    ev(STO_EV_USB_CONFIGURED);
    CHECK(ev(STO_EV_FAILED) == STO_EXPORTED && a.abort_drain && msc_ready);
    CHECK(ev(STO_EV_HOST_EJECT) == STO_REMOUNTING && !msc_ready);
    CHECK(ev(STO_EV_FAILED) == STO_UNREADABLE);
}

/* Unplugged and plugged in again before the drain finished: the second configuration is the one that counts. */
static void replugged_while_draining(void)
{
    in(STO_READY);
    ev(STO_EV_USB_CONFIGURED);
    ev(STO_EV_VBUS_OFF);
    ev(STO_EV_USB_CONFIGURED);
    CHECK(ev(STO_EV_DRAINED) == STO_EXPORTED && msc_ready);
}

/* The ride save of an aborted handoff answers late, after the next handoff began: only the current one counts. */
static void late_ride_closed_of_aborted_drain(void)
{
    in(STO_READY);
    ev(STO_EV_USB_CONFIGURED);
    uint32_t first = st.drain;
    CHECK(storage_ride_closed_current(&st, first));
    ev(STO_EV_FAILED);                              /* aborted: the raw disk goes to the computer */
    CHECK(!storage_ride_closed_current(&st, first));
    ev(STO_EV_HOST_EJECT);
    ev(STO_EV_MOUNT_OK);
    ev(STO_EV_USB_CONFIGURED);                      /* the next handoff */
    CHECK(st.state == STO_DRAINING && st.drain != first);
    CHECK(!storage_ride_closed_current(&st, first));
    CHECK(storage_ride_closed_current(&st, st.drain));
}

/* Ejected but the cable stays: the bus is still configured, yet reads must be refused from now on. */
static void ejected_not_unplugged(void)
{
    in(STO_READY);
    ev(STO_EV_USB_CONFIGURED);
    ev(STO_EV_DRAINED);
    CHECK(msc_ready);
    ev(STO_EV_HOST_EJECT);
    CHECK(!msc_ready);
    ev(STO_EV_MOUNT_OK);
    CHECK(st.state == STO_READY && !msc_ready);
    ev(STO_EV_USB_SUSPEND);
    CHECK(st.state == STO_READY && !msc_ready);
}

static void link_projection(void)
{
    CHECK_EQ(storage_link_state(STO_NO_MEDIUM, false), 2);
    CHECK_EQ(storage_link_state(STO_UNREADABLE, false), 3);
    CHECK_EQ(storage_link_state(STO_READY, false), 0);
    CHECK_EQ(storage_link_state(STO_READY, true), 4);
    CHECK_EQ(storage_link_state(STO_POWERED_OFF, false), 0);
    CHECK_EQ(storage_link_state(STO_DRAINING, false), 1);
    CHECK_EQ(storage_link_state(STO_EXPORTED, false), 1);
    CHECK_EQ(storage_link_state(STO_REMOUNTING, false), 1);
}

static void msc_stays_in_data_partition(void)
{
    uint32_t abs = 0;
    CHECK(storage_msc_lba(1000, 500, 0, 1, &abs) == 0 && abs == 1000);
    CHECK(storage_msc_lba(1000, 500, 499, 1, &abs) == 0 && abs == 1499);
    CHECK_EQ(storage_msc_lba(1000, 500, 499, 2, &abs), -1);
    CHECK_EQ(storage_msc_lba(1000, 500, 500, 1, &abs), -1);
    CHECK_EQ(storage_msc_lba(1000, 500, 0xFFFFFFFFu, 2, &abs), -1);   /* no wrap-around */
}

int main(void)
{
    RUN(row_no_medium);
    RUN(row_mounting);
    RUN(row_ready);
    RUN(row_unreadable);
    RUN(row_powered_off);
    RUN(row_draining);
    RUN(row_exported);
    RUN(row_remounting);
    RUN(configured_during_remount);
    RUN(unplugged_while_draining);
    RUN(io_error_while_draining);
    RUN(replugged_while_draining);
    RUN(late_ride_closed_of_aborted_drain);
    RUN(ejected_not_unplugged);
    RUN(link_projection);
    RUN(msc_stays_in_data_partition);
    return DONE();
}
