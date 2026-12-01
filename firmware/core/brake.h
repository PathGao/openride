/* Braking seen by the IMU (PROTOCOL §13.14 RIDE_EVENT_BRAKE): a clear deceleration along the direction of travel.
 * Input is the longitudinal acceleration in m/s^2 (negative = slowing), gravity and the mount angle removed; the
 * mount calibration that produces it belongs to fusion and is not written yet. Thresholds are proposals. */
#ifndef OPENRIDE_BRAKE_H
#define OPENRIDE_BRAKE_H
#include <stdbool.h>
#include <stdint.h>

#define BRAKE_ON_MS2 2.5f        /* about a firm stop; rolling resistance and wind stay well under 1 */
#define BRAKE_OFF_MS2 1.0f
#define BRAKE_ON_MS 150          /* a pothole is shorter */
#define BRAKE_OFF_MS 300
#define BRAKE_MIN_MPS 3.0f       /* walking pace and slower: no brake light */

typedef enum { BRAKE_NONE, BRAKE_START, BRAKE_END } brake_edge_t;

typedef struct {
    bool active, init;
    float decel;                 /* filtered, m/s^2, positive = slowing */
    float peak;
    uint32_t last_ms, since_ms;  /* since_ms: the filtered value has been past the threshold since */
    bool past;
} brake_t;

void brake_init(brake_t *b);
brake_edge_t brake_feed(brake_t *b, float a_long, float speed_mps, uint32_t now_ms);
uint32_t brake_level(const brake_t *b);   /* peak of this braking, 0.1 m/s^2 (RideEvent.level) */

#endif
