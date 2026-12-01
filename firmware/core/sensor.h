/* BLE sensor characteristics the device reads as a central (FIRMWARE §8.1): Heart Rate Measurement (0x2A37),
 * CSC Measurement (0x2A5B), Cycling Power Measurement (0x2A63). Parsing and revolution-to-rate maths only;
 * the GATT client that subscribes lives in port/. */
#ifndef OPENRIDE_SENSOR_H
#define OPENRIDE_SENSOR_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    bool has_wheel, has_crank, has_power;
    bool wheel_evt_2048;      /* Cycling Power: wheel_evt counts 1/2048 s. Halving it would wrap at 32768, not 65536 */
    uint32_t wheel_revs;
    uint16_t wheel_evt;       /* 1/1024 s (CSC) */
    uint16_t crank_revs, crank_evt;   /* 1/1024 s */
    int16_t power_w;
} sensor_meas_t;

/* -1 when malformed. */
int sensor_parse_hr(const uint8_t *d, size_t n, uint16_t *bpm);
int sensor_parse_csc(const uint8_t *d, size_t n, sensor_meas_t *out);
int sensor_parse_power(const uint8_t *d, size_t n, sensor_meas_t *out);

/* Revolutions per minute from cumulative counters with 1/1024 s event times. A repeated event time means
 * no new revolution; after SENSOR_STALE_REPEATS of them the rate drops to 0 (stopped). */
#define SENSOR_STALE_REPEATS 3
typedef struct { bool rev16; bool have; uint32_t revs; uint16_t evt; uint8_t repeats; float rpm; } sensor_rate_t;   /* rev16: crank counters wrap at 16 bits */
/* Returns the current rpm (0 until two events have been seen). */
float sensor_rate_feed(sensor_rate_t *r, uint32_t revs, uint16_t evt);

#endif
