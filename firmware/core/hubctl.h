/* The 57X's side of the sensor hub (docs/SENSOR-HUB.md §3.5, FIRMWARE §8.1): the pairing list lives here and only here.
 * The hub forgets everything on reset and pushes HubInfo{req 0}; then, and whenever a HubInfo shows a hub that does
 * not have them, the ANT+ network key and the whole list go down again. Until pairing records and the pairing menu
 * exist, a list without a sensor of some type keeps a hub scan open and takes the first device found of that type.
 *
 * Who connects BLE sensors is a build option. Default: the hub (ANT+ and BLE). With OPENRIDE_BLE_SENSORS_57X the
 * 57X's own central does (port/sifli/ble_zbt.c), and the hub is sent ANT+ entries only and never scans BLE.
 * Pure logic: frames go out through hubctl_io_t.write, events come from hub_client_feed. */
#ifndef OPENRIDE_HUBCTL_H
#define OPENRIDE_HUBCTL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "hub_client.h"

#ifdef OPENRIDE_BLE_SENSORS_57X
#define HUBCTL_BLE_ON_HUB false
#else
#define HUBCTL_BLE_ON_HUB true
#endif

#define HUBCTL_MAX 12                 /* SetSensors.sensors max_count (hub.options) */
#define HUBCTL_SCAN_RETRY_MS 10000    /* after a refused or ended adoption scan */

typedef struct {
    void *ctx;
    void (*write)(void *ctx, const uint8_t *b, size_t n);
    void (*link)(void *ctx, const sens_id_t *id, bool up);   /* a listed sensor's link changed */
} hubctl_io_t;

typedef struct {
    hub_sensor_ref_t list[HUBCTL_MAX];
    bool up[HUBCTL_MAX];
    int n;
    bool has_key;
    uint8_t key[8];
    bool synced;                      /* the hub got the key and the list since it last started */
    bool ant;                         /* its ANT stack is up and has our key */
    bool scanning;                    /* an adoption scan is asked for or running */
    uint32_t scan_req, scan_after_ms;
    uint32_t req;
    uint8_t buf[HUB_WIRE_MAX];
} hubctl_t;

/* key NULL: no ANT+ network key, ANT+ stays off. */
void hubctl_init(hubctl_t *h, const uint8_t key[8]);
/* The 57X reset or powered off the hub: every link is down, nothing is sent until its HubInfo. */
void hubctl_reset(hubctl_t *h, const hubctl_io_t *io);
void hubctl_event(hubctl_t *h, const hub_ev_t *e, uint32_t now_ms, const hubctl_io_t *io);
/* Starts the adoption scan when a type is missing. */
void hubctl_tick(hubctl_t *h, uint32_t now_ms, const hubctl_io_t *io);
/* GetInfo: the supervisor's ping, and a way back in sync after the 57X restarted alone. */
void hubctl_probe(hubctl_t *h, const hubctl_io_t *io);
/* Replace the pairing list; false when it has more than HUBCTL_MAX entries. */
bool hubctl_set_list(hubctl_t *h, const hub_sensor_ref_t *list, int n, const hubctl_io_t *io);

#endif
