/* RECORDING.md rows into fusion and sensors, the same way the device's threads pass them (FIRMWARE §5.6, §7.2).
 * Shared by the PC simulator and the host tests so a replay is fed one way only.
 *  - location row: one GNSS epoch; HDOP = h_acc / 4 (the phone gives no HDOP), 12 satellites, C/N0 38.
 *  - acc, gyro rows: an IMU sample on each gyro row with the latest acc. Calibrated values; mag and _u are skipped.
 *  - baro row: fusion_on_baro.
 *  - ble row: heart rate, CSC, power and Varia radar through sensors (one source per service: the recording hashes
 *    addresses), then the speed source's wheel and the cadence on to fusion.
 * NMEA and event rows are the caller's. */
#ifndef OPENRIDE_REPLAY_H
#define OPENRIDE_REPLAY_H
#include <stdbool.h>
#include "fusion.h"
#include "recording.h"
#include "sensors.h"

typedef struct {
    rcd_meta_t meta;
    fusion_t *fus;
    sensors_t *sens;
    float acc[3];
    bool have_acc;
} replay_t;

void replay_init(replay_t *r, const rcd_meta_t *meta, fusion_t *fus, sensors_t *sens);
uint32_t replay_ms(const replay_t *r, int64_t t_ns);   /* monotonic ms since the recording's start */
/* false: a kind left to the caller (nmea, event) */
bool replay_feed(replay_t *r, const rcd_event_t *ev);

#endif
