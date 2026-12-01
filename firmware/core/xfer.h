/* File transfer state machines, PROTOCOL §11.3–11.6.
 * Pure logic: *_step only changes the state struct and fills an action list; the ble/fs threads
 * perform the actions and feed results back as events. Async results (sync done, verify done)
 * carry the generation they were started with and are dropped when it is no longer current. */
#ifndef OPENRIDE_XFER_H
#define OPENRIDE_XFER_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    XFER_IDLE,          /* receiver: no transfer ("（无）" row) */
    XFER_BEGIN_SENT, XFER_STREAMING, XFER_END_SENT,   /* sender, §11.4 */
    XFER_RECEIVING, XFER_VERIFYING,                   /* receiver, §11.5 */
    XFER_DONE, XFER_FAILED, XFER_CANCELLED            /* terminal */
} xfer_state_t;

typedef enum {
    XEV_BEGIN,          /* rx: TransferBegin. verdict/resume_offset/window come from the fs/ble policy check */
    XEV_READY,          /* tx: TransferReady */
    XEV_CHUNK,          /* rx: TransferChunk */
    XEV_ACK,            /* tx: TransferAck */
    XEV_END,            /* rx: TransferEnd */
    XEV_DONE,           /* tx: TransferDone */
    XEV_RESULT_ERR,     /* tx: Result error for our Begin */
    XEV_PEER_CANCEL,    /* both: TransferCancel from the peer */
    XEV_LOCAL_CANCEL,   /* both: USB mode, low battery... code = reason */
    XEV_DISCONNECT,     /* both */
    XEV_TICK,           /* both: timers, now_ms */
    XEV_TX_ROOM,        /* tx: link can take one more chunk of up to len bytes */
    XEV_SYNCED,         /* rx: fs finished syncing up to offset (gen) */
    XEV_VERIFIED,       /* rx: check result (gen, code = Done code: OK, CHECKSUM, INCOMPATIBLE, BAD_REQUEST...) */
} xfer_event_kind_t;

typedef struct {
    xfer_event_kind_t kind;
    uint32_t now_ms;
    uint32_t xfer_id;
    uint32_t offset;       /* CHUNK, ACK, READY(start_offset), SYNCED */
    uint32_t len;          /* CHUNK data length, TX_ROOM max chunk */
    const uint8_t *data;   /* CHUNK */
    uint32_t window;       /* ACK, READY, BEGIN (rx window to offer) */
    bool     gap;          /* ACK */
    uint16_t code;         /* DONE, RESULT_ERR, CANCEL reasons, VERIFIED result, BEGIN verdict (ResultCode) */
    uint32_t gen;          /* SYNCED, VERIFIED */
    /* BEGIN only */
    uint8_t  kind_map_frame;  /* 1 if TRANSFER_MAP_FRAME */
    uint8_t  durable;         /* 1 if acks must wait for fs sync (disk kinds, FIRMWARE) */
    uint8_t  resumable;       /* 1 for VECTOR_PACK, RIDE_FIT, FIRMWARE */
    uint32_t total_size;
    uint32_t resume_offset;   /* bytes already held for this sha256 */
} xfer_event_t;

typedef enum {
    XACT_SEND_READY,    /* offset = start_offset, window */
    XACT_SEND_ACK,      /* offset, window, gap */
    XACT_SEND_DONE,     /* code */
    XACT_SEND_CANCEL,   /* code */
    XACT_SEND_RESULT,   /* code: reject a Begin (receiver = device) */
    XACT_WRITE,         /* offset, len, data: store chunk bytes */
    XACT_SYNC,          /* gen, offset: make bytes up to offset durable, then send XEV_SYNCED */
    XACT_VERIFY,        /* gen: check sha256/crc32 (and the pack/style header) over total bytes, then send XEV_VERIFIED */
    XACT_COMMIT,        /* move .part to its final place / hand the frame to ui */
    XACT_KEEP_PART,     /* stop, keep received bytes for resume */
    XACT_DROP_PART,     /* stop, delete received bytes */
    XACT_SEND_BEGIN,    /* tx */
    XACT_SEND_CHUNK,    /* tx: offset, len */
    XACT_SEND_END,      /* tx */
} xfer_action_kind_t;

typedef struct {
    xfer_action_kind_t kind;
    uint32_t xfer_id, offset, len, window, gen;
    const uint8_t *data;
    uint16_t code;
    bool gap;
} xfer_action_t;

#define XFER_MAX_ACTIONS 6
typedef struct { xfer_action_t a[XFER_MAX_ACTIONS]; uint8_t n; } xfer_actions_t;

#define XFER_ACK_IDLE_MS   200u
#define XFER_RX_TIMEOUT_MS 15000u
#define XFER_TX_RETRY_MS   2000u
#define XFER_TX_RETRIES    3u
#define XFER_END_TOTAL_MS  30000u

typedef struct {
    xfer_state_t state;
    uint32_t id, total, window, gen;
    uint32_t received;      /* next expected offset */
    uint32_t durable;       /* bytes persisted (== received for PSRAM kinds) */
    uint32_t acked;         /* last offset reported in an Ack/Ready */
    uint32_t last_chunk_ms;
    bool map_frame, need_sync, resumable;
    bool sync_pending;
    bool peer_cancelled, disconnected;   /* noted during VERIFYING */
} xfer_rx_t;

typedef struct {
    xfer_state_t state;
    uint32_t id, total, window;
    uint32_t sent, acked;
    uint32_t last_progress_ms, end_sent_ms;
    uint8_t  retries;
} xfer_tx_t;

void xfer_rx_init(xfer_rx_t *x);
xfer_state_t xfer_rx_step(xfer_rx_t *x, const xfer_event_t *ev, xfer_actions_t *out);

/* Sender starts in BEGIN_SENT and emits SEND_BEGIN. */
void xfer_tx_start(xfer_tx_t *x, uint32_t xfer_id, uint32_t total, uint32_t now_ms, xfer_actions_t *out);
xfer_state_t xfer_tx_step(xfer_tx_t *x, const xfer_event_t *ev, xfer_actions_t *out);

bool xfer_terminal(xfer_state_t s);

#endif
