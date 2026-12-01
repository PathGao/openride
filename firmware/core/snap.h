/* Published snapshots, FIRMWARE §3.2 and §17. Each snapshot has exactly one writer.
 * snap_publish/snap_read need a scheduler lock and live in port/ (not in core). */
#ifndef OPENRIDE_SNAP_H
#define OPENRIDE_SNAP_H
#include <stdbool.h>
#include <stdint.h>

typedef enum { FUS_NO_FIX, FUS_PHONE, FUS_GNSS, FUS_DR, FUS_REJOIN, FUS_DR_LOST } fusion_state_t;

typedef struct {                  /* writer: fusion */
    int64_t  utc_ms;
    double   lat, lon;            /* WGS-84; meaningless in FUS_NO_FIX */
    float    alt_m, speed_mps, heading_deg, hacc_m;
    bool     heading_valid;       /* false at low speed: map freezes its rotation */
    bool     alt_valid;
    fusion_state_t state;
    uint32_t dist_m;
} snap_pos_t;

enum { SNAP_HAS_HR = 1, SNAP_HAS_POWER = 2, SNAP_HAS_CADENCE = 4, SNAP_HAS_SPEED = 8 };

typedef struct {                  /* writer: sensors (core/sensors.c). A missing sensor is absent, not 0 */
    uint8_t  present;
    uint16_t hr_bpm, power_w, cadence_rpm;
    float    wheel_speed_mps;
} snap_sensor_t;

#endif
