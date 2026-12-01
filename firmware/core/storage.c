#include "storage.h"
#include <string.h>
#include "openride/link/live.pb.h"

void storage_init(storage_t *st, bool medium_found)
{
    memset(st, 0, sizeof *st);
    st->state = medium_found ? STO_MOUNTING : STO_NO_MEDIUM;
}

/* UNREADABLE + USB configured: export the raw disk so the computer can format it. */
static storage_state_t export_raw(storage_t *st, storage_actions_t *a)
{
    if (!st->block_ok) {
        a->msc_no_medium = true;
        return STO_UNREADABLE;
    }
    a->msc_ready = true;
    return STO_EXPORTED;
}

/* A mount failed. A USB configuration remembered meanwhile must not be lost (it never comes again). */
static storage_state_t mount_failed(storage_t *st, storage_actions_t *a)
{
    bool pending = st->pending_export;
    st->pending_export = st->pending_sleep = false;
    return pending ? export_raw(st, a) : STO_UNREADABLE;
}

static storage_state_t step(storage_t *st, storage_event_t e, storage_actions_t *a)
{
    storage_state_t s = st->state;
#define UNREACHABLE do { a->unreachable = true; return s; } while (0)
    switch (s) {
    case STO_NO_MEDIUM:
        switch (e) {
        case STO_EV_MOUNT_OK: case STO_EV_FAILED: case STO_EV_DRAINED: UNREACHABLE;
        case STO_EV_USB_CONFIGURED: a->msc_no_medium = true; return s;
        case STO_EV_WAKE: a->reply = STO_REPLY_NO_STORAGE; return s;
        default: return s;
        }
    case STO_MOUNTING:
        switch (e) {
        case STO_EV_MOUNT_OK: {
            a->scan = true;
            bool sleep = st->pending_sleep;
            st->pending_sleep = false;
            if (st->pending_export) {
                st->pending_export = false;
                st->host_left = false;
                a->drain = true;
                return STO_DRAINING;
            }
            if (sleep && st->can_sleep) {
                a->unmount = a->power_off = true;
                return STO_POWERED_OFF;
            }
            return STO_READY;
        }
        case STO_EV_FAILED: return mount_failed(st, a);
        case STO_EV_USB_CONFIGURED: st->pending_export = true; return s;
        case STO_EV_DRAINED: UNREACHABLE;
        case STO_EV_VBUS_OFF: st->pending_export = false; return s;
        case STO_EV_SLEEP_REQ: st->pending_sleep = true; return s;
        case STO_EV_WAKE: a->reply = STO_REPLY_QUEUE; return s;
        default: return s;
        }
    case STO_READY:
        switch (e) {
        case STO_EV_MOUNT_OK: case STO_EV_DRAINED: case STO_EV_HOST_EJECT: UNREACHABLE;
        case STO_EV_FAILED: a->lose_disk = true; return STO_UNREADABLE;
        case STO_EV_USB_CONFIGURED: st->host_left = false; a->drain = true; return STO_DRAINING;
        case STO_EV_SLEEP_REQ:
            if (!st->can_sleep) { a->sleep_rejected = true; return s; }
            a->unmount = a->power_off = true;
            return STO_POWERED_OFF;
        case STO_EV_WAKE: a->reply = STO_REPLY_OK; return s;
        default: return s;
        }
    case STO_UNREADABLE:
        switch (e) {
        case STO_EV_MOUNT_OK: case STO_EV_DRAINED: UNREACHABLE;
        case STO_EV_USB_CONFIGURED: return export_raw(st, a);
        case STO_EV_SLEEP_REQ: a->power_off = true; return s;
        case STO_EV_WAKE: a->reply = STO_REPLY_NO_STORAGE; return s;
        default: return s;
        }
    case STO_POWERED_OFF:
        switch (e) {
        case STO_EV_MOUNT_OK: case STO_EV_FAILED: case STO_EV_DRAINED: UNREACHABLE;
        case STO_EV_USB_CONFIGURED: st->pending_export = true; a->power_on = a->mount = true; return STO_MOUNTING;
        case STO_EV_WAKE: a->power_on = a->mount = true; a->reply = STO_REPLY_QUEUE; return STO_MOUNTING;
        default: return s;
        }
    case STO_DRAINING:
        switch (e) {
        case STO_EV_MOUNT_OK: UNREACHABLE;
        case STO_EV_FAILED:          /* the computer is still there: hand it the raw disk, as a failed mount does */
            a->abort_drain = true;
            if (st->host_left) { st->host_left = false; return STO_UNREADABLE; }
            return export_raw(st, a);
        case STO_EV_USB_CONFIGURED: st->host_left = false; return s;   /* replugged: the new host wants the disk */
        case STO_EV_DRAINED:
            if (st->host_left) { st->host_left = false; a->mount = true; return STO_REMOUNTING; }
            a->msc_ready = true;
            return STO_EXPORTED;
        case STO_EV_HOST_EJECT: case STO_EV_VBUS_OFF: st->host_left = true; return s;
        case STO_EV_SLEEP_REQ: a->sleep_rejected = true; return s;
        case STO_EV_WAKE: a->reply = STO_REPLY_BUSY; return s;
        default: return s;
        }
    case STO_EXPORTED:
        switch (e) {
        case STO_EV_MOUNT_OK: case STO_EV_DRAINED: UNREACHABLE;
        case STO_EV_HOST_EJECT: case STO_EV_VBUS_OFF: a->msc_not_ready = a->mount = true; return STO_REMOUNTING;
        case STO_EV_SLEEP_REQ: a->sleep_rejected = true; return s;
        case STO_EV_WAKE: a->reply = STO_REPLY_BUSY; return s;
        default: return s;        /* USB suspend keeps the export: the computer still has the disk cached */
        }
    case STO_REMOUNTING:
        switch (e) {
        case STO_EV_MOUNT_OK:
            a->remount_checks = true;
            if (st->pending_export) {
                st->pending_export = false;
                st->host_left = false;
                a->drain = true;
                return STO_DRAINING;
            }
            return STO_READY;
        case STO_EV_FAILED: return mount_failed(st, a);
        case STO_EV_USB_CONFIGURED: st->pending_export = true; return s;
        case STO_EV_DRAINED: UNREACHABLE;
        case STO_EV_VBUS_OFF: st->pending_export = false; return s;
        case STO_EV_SLEEP_REQ: a->sleep_rejected = true; return s;
        case STO_EV_WAKE: a->reply = STO_REPLY_BUSY; return s;
        default: return s;
        }
    }
#undef UNREACHABLE
    a->unreachable = true;
    return s;
}

storage_state_t storage_step(storage_t *st, storage_event_t e, storage_actions_t *out)
{
    memset(out, 0, sizeof *out);
    st->state = step(st, e, out);
    if (out->drain) st->drain++;
    return st->state;
}

bool storage_ride_closed_current(const storage_t *st, uint32_t drain)
{
    return st->state == STO_DRAINING && drain == st->drain;
}

int storage_link_state(storage_state_t s, bool full)
{
    switch (s) {
    case STO_NO_MEDIUM: return openride_link_StorageState_STORAGE_NO_CARD;
    case STO_UNREADABLE: return openride_link_StorageState_STORAGE_UNREADABLE;
    case STO_DRAINING: case STO_EXPORTED: case STO_REMOUNTING: return openride_link_StorageState_STORAGE_USB_MODE;
    case STO_READY: return full ? openride_link_StorageState_STORAGE_FULL : openride_link_StorageState_STORAGE_OK;
    default: return openride_link_StorageState_STORAGE_OK;      /* MOUNTING is not projected; POWERED_OFF is a sleeping READY */
    }
}

int storage_msc_lba(uint32_t part_start, uint32_t part_blocks, uint32_t lba, uint32_t n, uint32_t *abs)
{
    if (lba >= part_blocks || n > part_blocks - lba) return -1;
    *abs = part_start + lba;
    return 0;
}
