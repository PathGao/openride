/* The sensors thread's merge of BLE and ANT+ readings (research/ant-plus.md 5.3, FIRMWARE §3.2): one source per
 * role, values absent (never 0) when the source is gone, and the radar. The only writer of snap_sensor_t.
 * Readings come in two forms: decoded by the sensor hub (sensors_feed_reading, sensors_feed_radar; ANT+, and BLE
 * unless OPENRIDE_BLE_SENSORS_57X) and raw BLE notifications from the 57X's own central (sensors_feed_ble).
 *
 * Source per role: the user's choice when there is one (the same device broadcasting on both BLE and ANT+ is two
 * sources and is not merged). Without a choice the first source heard takes the role, and an ANT+ source replaces a
 * BLE one (ANT+ broadcasts do not use up the sensor's BLE connections). A source silent for SENS_STALE_MS loses
 * its values: ANT+ has no disconnect event, BLE disconnects also come through sensors_link. A heart rate of 0 (strap
 * without skin contact) is not a reading, so the value goes stale instead of showing 0. */
#ifndef OPENRIDE_SENSORS_H
#define OPENRIDE_SENSORS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "antp.h"
#include "radar.h"
#include "sensor.h"
#include "snap.h"

#define SENS_STALE_MS 5000
#define SENS_WHEEL_M 2.105f        /* 700x25C, until the pairing record carries the circumference */

enum { SENS_BLE, SENS_ANT };
/* BLE: the 6-byte address. ANT+: device number (2 bytes), device type, transmission type. */
typedef struct { uint8_t transport; uint8_t a[6]; } sens_id_t;
typedef enum { SENS_HR, SENS_POWER, SENS_SPEED, SENS_CADENCE, SENS_RADAR, SENS_ROLES } sens_role_t;
/* BLE characteristics the sensors thread gets: 0x2A37, 0x2A5B, 0x2A63, and the Varia V1 stream. */
typedef enum { SENS_BLE_HR, SENS_BLE_CSC, SENS_BLE_POWER, SENS_BLE_RADAR_V1 } sens_ble_kind_t;

sens_id_t sens_ant_id(uint16_t num, uint8_t type, uint8_t trans);

typedef struct {
    bool has;                      /* a source holds the role */
    sens_id_t id;
    uint32_t last_ms;
    sensor_rate_t rate;            /* wheel or crank revolutions of this source */
    uint32_t raw;                  /* speed: the source's last wheel counter and event time, valid when raw_ok */
    uint16_t raw_evt;
    bool raw_ok;
    bool pm;                       /* speed: a power meter's wheel data, below a speed sensor */
} sens_slot_t;

typedef struct {
    bool chosen[SENS_ROLES];
    sens_id_t choice[SENS_ROLES];
    sens_slot_t slot[SENS_ROLES];
    snap_sensor_t snap;
    radar_t radar;                 /* the radar source's state when it sends V1 notifications */
    bool radar_hub;                /* the radar source is on the hub: radar_snap holds its view */
    radar_snap_t radar_snap;
    float wheel_m;
    /* For fusion: the speed source's wheel revolutions, continuous across 16-bit wraps and source changes (a new
     * source adds nothing until its second reading). wheel_new: a reading came in since the owner last cleared it. */
    uint32_t wheel_cum;
    uint16_t wheel_evt;
    bool wheel_new;
    bool cad_new;                  /* a cadence reading came in (snap.cadence_rpm) since the owner last cleared it */
} sensors_t;

void sensors_init(sensors_t *s);
/* The user's source for a role; NULL clears the choice. The role's values go until that source is heard. */
void sensors_choose(sensors_t *s, sens_role_t role, const sens_id_t *id);
/* -1 malformed or not this kind. */
int sensors_feed_ble(sensors_t *s, const sens_id_t *id, sens_ble_kind_t k, const uint8_t *d, size_t n, uint32_t now_ms);
/* One reading the hub decoded (ANT+ page or BLE characteristic). -1 when it carries nothing. */
int sensors_feed_reading(sensors_t *s, const sens_id_t *id, const antp_reading_t *r, uint32_t now_ms);
/* The hub's radar view of source `id`; connected = false frees the role at once. */
void sensors_feed_radar(sensors_t *s, const sens_id_t *id, const radar_snap_t *v, uint32_t now_ms);
/* A BLE source disconnected: its roles are free at once. */
void sensors_link_down(sensors_t *s, const sens_id_t *id);
/* Drop silent sources; the snapshot and radar view as of now. */
void sensors_get(sensors_t *s, uint32_t now_ms, snap_sensor_t *snap, radar_snap_t *radar);

#endif
