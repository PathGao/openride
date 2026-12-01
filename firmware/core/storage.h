/* Data disk state machine, FIRMWARE §10.2. The fs thread is the only writer: it sets the two inputs,
 * calls storage_step and performs the actions. Pure: nothing here touches hardware. Prefix STO_. */
#ifndef OPENRIDE_STORAGE_H
#define OPENRIDE_STORAGE_H
#include <stdbool.h>
#include <stdint.h>

typedef enum { STO_NO_MEDIUM, STO_MOUNTING, STO_READY, STO_UNREADABLE, STO_POWERED_OFF,
               STO_DRAINING, STO_EXPORTED, STO_REMOUNTING } storage_state_t;
typedef enum { STO_EV_MOUNT_OK,
               STO_EV_FAILED,           /* mount failed or I/O error while running */
               STO_EV_USB_CONFIGURED,   /* edge event: never dropped, remembered while busy */
               STO_EV_DRAINED, STO_EV_HOST_EJECT, STO_EV_VBUS_OFF,
               STO_EV_USB_SUSPEND, STO_EV_SLEEP_REQ, STO_EV_WAKE /* file request or screen on */ } storage_event_t;

/* Answer to a file request (STO_EV_WAKE). */
typedef enum { STO_REPLY_NONE, STO_REPLY_OK, STO_REPLY_QUEUE, STO_REPLY_NO_STORAGE, STO_REPLY_BUSY } storage_reply_t;

typedef struct {
    bool unreachable;            /* a 不可达 cell: nothing changed, the caller logs it */
    bool power_on, mount;        /* power the medium (if off) and mount; REMOUNTING checks the FAT clean bit first */
    bool scan;                   /* MOUNTING done: unfinished activities, .ready files in /.incoming/ */
    bool remount_checks;         /* REMOUNTING done: layout, LayoutInfo.revision + 1, map files, /firmware/ */
    bool drain;                  /* run the DRAINING steps, then send STO_EV_DRAINED */
    bool abort_drain;
    bool lose_disk;              /* 「失去数据盘」: stop recording, release maps, cancel transfers, push DeviceStatus */
    bool unmount, power_off;
    bool msc_ready, msc_not_ready, msc_no_medium;   /* MSC ready flag is true only in EXPORTED */
    bool sleep_rejected;
    storage_reply_t reply;
} storage_actions_t;

typedef struct {
    storage_state_t state;
    bool pending_export, host_left, pending_sleep;
    uint32_t drain;              /* handoff number: +1 each time DRAINING is entered */
    /* inputs the fs thread sets before stepping */
    bool can_sleep;              /* no request in flight and recording is 未开始 */
    bool block_ok;               /* the block device initialises (an unreadable disk can still be exported) */
} storage_t;

void storage_init(storage_t *st, bool medium_found);   /* NO_MEDIUM or MOUNTING */
/* Only changes *st and *out. */
storage_state_t storage_step(storage_t *st, storage_event_t e, storage_actions_t *out);
/* An answer of the ride save for handoff `drain` (DRAINING step 4) belongs to the handoff in progress. A late one
 * from an aborted handoff must not finish the next. */
bool storage_ride_closed_current(const storage_t *st, uint32_t drain);
/* StorageState on the link (live.proto); `full` is READY with free space under the threshold. */
int storage_link_state(storage_state_t s, bool full);
/* MSC LBA of the computer -> absolute block on the medium. -1 when the range leaves the data partition. */
int storage_msc_lba(uint32_t part_start, uint32_t part_blocks, uint32_t lba, uint32_t n, uint32_t *abs);

#endif
