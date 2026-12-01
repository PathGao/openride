/* The sensor hub's logic (docs/SENSOR-HUB.md §4), free of Zephyr and the radio stacks so it runs on a PC.
 * One thread calls everything here: decoded main controller messages, radio events from the ANT and BLE ports,
 * and a periodic tick. What it wants done goes out through hub_io_t; the ports and the tests implement it.
 *
 * The main controller owns the pairing list. The hub keeps the last SetSensors in RAM only and announces every reset
 * with a HubInfo (req 0), after which the main controller sends the key and the list again.
 *
 * Per wanted sensor (L2, state x event):
 *   ANT+  channel: NONE -(open ok)-> SEARCHING -(page)-> CONNECTED -(go to search)-> SEARCHING
 *                  SEARCHING/CONNECTED -(closed by stack: search timeout)-> NONE, reopened after HUB_ANT_RETRY_MS
 *   BLE:           WAIT -(tick, nobody connecting)-> CONNECTING -(up)-> CONNECTED -(down)-> WAIT (+HUB_BLE_RETRY_MS)
 *                  CONNECTING -(failed)-> WAIT (+HUB_BLE_RETRY_MS)
 *   any            -(removed from the list / POWER_IDLE)-> closed or disconnected; events for it afterwards are dropped
 * A channel the hub closed stays reserved until the stack reports it closed, so a late page cannot land on a new owner. */
#ifndef OPENRIDE_HUB_H
#define OPENRIDE_HUB_H
#include <stdbool.h>
#include <stdint.h>
#include "openride/hub/hub.pb.h"
#include "radar.h"

#define HUB_MAX_SENSORS 12          /* SetSensors.sensors max_count (hub.options) */
#define HUB_ANT_CHANNELS 15         /* sdk-ant CONFIG_ANT_TOTAL_CHANNELS_ALLOCATED default */
#define HUB_ANT_EXCLUDE 4           /* ANT exclusion list entries per scan channel */
#define HUB_ANT_RETRY_MS 10000      /* a wanted channel that timed out searching opens again after this */
#define HUB_BLE_RETRY_MS 5000
#define HUB_RADAR_MIN_MS 250        /* Radar pushes at most this often */
#define HUB_FOUND_MAX 32            /* devices reported once per scan */

typedef struct { uint16_t num; uint8_t type, trans; } hub_ant_id_t;

typedef struct {
    hub_ant_id_t id;                /* num 0 / trans 0: wildcard */
    uint16_t period;                /* 1/32768 s */
    uint8_t search_timeout;         /* x 2.5 s */
    uint8_t n_exclude;
    hub_ant_id_t exclude[HUB_ANT_EXCLUDE];
} hub_ant_cfg_t;

typedef struct {
    void *ctx;
    void (*send)(void *ctx, const openride_hub_HubMsg *m);
    bool (*ant_key)(void *ctx, const uint8_t key[8]);
    bool (*ant_open)(void *ctx, uint8_t ch, const hub_ant_cfg_t *c);   /* assign, configure, open */
    void (*ant_close)(void *ctx, uint8_t ch);                            /* hub_ant_closed follows */
    bool (*ble_scan)(void *ctx, bool on);
    bool (*ble_connect)(void *ctx, const uint8_t addr[6], bool random, openride_link_SensorType type);
    void (*ble_disconnect)(void *ctx, const uint8_t addr[6]);           /* hub_ble_down follows */
    void (*power_off)(void *ctx);
} hub_io_t;

typedef enum { HUB_LINK_NONE, HUB_LINK_SEARCHING, HUB_LINK_CONNECTING, HUB_LINK_CONNECTED, HUB_LINK_WAIT } hub_link_t;

typedef struct {
    bool used;
    openride_hub_SensorId id;
    openride_link_SensorType type;
    hub_link_t st;
    openride_hub_LinkStatus reported;
    int ch;                          /* ANT channel, -1 none */
    uint32_t retry_at;
    radar_t radar;
    radar_snap_t radar_sent;
    bool radar_any;                  /* radar_sent holds something */
    uint32_t radar_ms;
} hub_sensor_t;

typedef enum { CH_FREE, CH_WANTED, CH_SCAN, CH_CLOSING } hub_ch_use_t;
typedef struct { hub_ch_use_t use; uint8_t owner; /* sensor index or scan type index */ } hub_ch_t;

typedef struct {
    hub_io_t io;
    bool ant_ok, key_set, active;
    openride_hub_ResetReason reset_reason;
    hub_sensor_t s[HUB_MAX_SENSORS];
    hub_ch_t ch[HUB_ANT_CHANNELS];
    /* scan */
    bool scanning, scan_ble;
    uint32_t scan_until;             /* 0: until ScanStop */
    uint8_t scan_types;              /* bit per SensorType */
    hub_ant_cfg_t scan_cfg[8];       /* by SensorType, ANT scan channels */
    bool scan_want_ant[8];
    int n_found;
    openride_hub_SensorId found[HUB_FOUND_MAX];
    int connecting;                  /* sensor index with a BLE connect in flight, -1 none */
    uint32_t dropped;                /* radio events for nothing we own */
} hub_t;

void hub_init(hub_t *h, const hub_io_t *io, bool ant_ok, openride_hub_ResetReason why);
/* Announce the reset (HubInfo, req 0). */
void hub_start(hub_t *h, uint32_t now);
void hub_main(hub_t *h, const openride_hub_MainMsg *m, uint32_t now);
void hub_tick(hub_t *h, uint32_t now);

/* ANT port: a broadcast with its extended channel id; rssi in dBm (0 when the stack gave none). */
void hub_ant_rx(hub_t *h, uint8_t ch, const uint8_t page[8], hub_ant_id_t id, int8_t rssi, uint32_t now);
void hub_ant_search(hub_t *h, uint8_t ch, uint32_t now);    /* EVENT_RX_FAIL_GO_TO_SEARCH */
void hub_ant_closed(hub_t *h, uint8_t ch, uint32_t now);    /* EVENT_CHANNEL_CLOSED, after the port unassigned it */

/* BLE port. type: what the advertised services say (SENSOR_TYPE_UNSPECIFIED: none we use). */
void hub_ble_adv(hub_t *h, const uint8_t addr[6], bool random, int8_t rssi, openride_link_SensorType type,
                 const char *name, uint32_t now);
void hub_ble_up(hub_t *h, const uint8_t addr[6], bool ok, uint32_t now);   /* connected and subscribed, or failed */
void hub_ble_down(hub_t *h, const uint8_t addr[6], uint32_t now);
void hub_ble_data(hub_t *h, const uint8_t addr[6], const uint8_t *d, uint16_t n, uint32_t now);

/* ANT+ device type for a SensorType, 0 for none; and back. */
uint8_t hub_ant_type(openride_link_SensorType t);
openride_link_SensorType hub_sensor_type(uint8_t ant_type);

#endif
