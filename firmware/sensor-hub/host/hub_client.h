/* Main-controller side of the sensor hub link (docs/SENSOR-HUB.md §3). Pure logic like firmware/core: the caller
 * feeds received UART bytes and writes what the encoders return. Readings come out as firmware/core structures:
 * sens_id_t (sensors.h), antp_reading_t (antp.h, with sensor_meas_t inside) and radar_snap_t (radar.h).
 *
 * The client does not keep the pairing list: the caller does (firmware/core/hubctl.c), and sends it with
 * hub_client_set_sensors after every HUB_EV_INFO with boot set (the hub reset and forgot it). */
#ifndef OPENRIDE_HUB_CLIENT_H
#define OPENRIDE_HUB_CLIENT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "antp.h"
#include "hub_wire.h"
#include "radar.h"
#include "sensors.h"

typedef enum {
    HUB_EV_INFO,          /* info; boot: pushed after a hub reset (req 0) */
    HUB_EV_RESULT,
    HUB_EV_FOUND,
    HUB_EV_SCAN,
    HUB_EV_LINK,
    HUB_EV_READING,
    HUB_EV_RADAR,
    HUB_EV_FAULT,
} hub_ev_kind_t;

/* A sensor as the main controller lists it: core id plus what it needs to connect again. */
typedef struct {
    sens_id_t id;
    bool ble_random;
    openride_link_SensorType type;
} hub_sensor_ref_t;

typedef struct {
    hub_ev_kind_t kind;
    uint32_t req;
    hub_sensor_ref_t sensor;          /* FOUND, LINK, READING, RADAR */
    union {
        struct { bool boot; uint32_t proto_version, min_proto_version; bool compatible, ant_available, ant_key_set;
                 uint32_t max_sensors; openride_hub_ResetReason reset_reason; char fw_version[24], soc[16]; } info;
        openride_hub_ResultCode result;
        struct { int32_t rssi; char name[30]; } found;
        bool scanning;
        openride_hub_LinkStatus link;
        struct { uint32_t t_ms; antp_reading_t r; } reading;
        struct { uint32_t t_ms; radar_snap_t snap; } radar;
        struct { openride_hub_FaultCode code; int32_t detail; } fault;
    } u;
} hub_ev_t;

typedef void (*hub_ev_fn)(void *ctx, const hub_ev_t *ev);

typedef struct {
    hub_rx_t rx;
    uint32_t undecodable;             /* frames with a good CRC whose payload did not decode */
    uint32_t skipped;                 /* frames of other types, bodies this client does not know */
} hub_client_t;

void hub_client_init(hub_client_t *c);
void hub_client_feed(hub_client_t *c, const uint8_t *b, size_t n, hub_ev_fn fn, void *ctx);

/* Encoders: whole frames into out, bytes written (0: does not fit). req 0 asks for no reply. */
size_t hub_client_get_info(uint32_t req, uint8_t *out, size_t cap);
size_t hub_client_set_ant_key(uint32_t req, const uint8_t key[8], uint8_t *out, size_t cap);
size_t hub_client_scan(uint32_t req, bool start, bool ant, bool ble, uint32_t timeout_s, uint8_t *out, size_t cap);
size_t hub_client_set_sensors(uint32_t req, const hub_sensor_ref_t *list, int n, uint8_t *out, size_t cap);
size_t hub_client_power(uint32_t req, openride_hub_PowerMode mode, uint8_t *out, size_t cap);

/* Conversions, for core/hubctl and the tests. */
openride_hub_SensorId hub_client_to_pb(const hub_sensor_ref_t *s);
hub_sensor_ref_t hub_client_from_pb(const openride_hub_SensorId *id, openride_link_SensorType type);

#endif
