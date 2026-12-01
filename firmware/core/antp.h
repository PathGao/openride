/* ANT+ device profile data pages, first batch (research/ant-plus.md 5.2): Bike Power, Bike Speed and Cadence,
 * Bike Speed, Bike Cadence, Heart Rate, Bike Radar. Input is one 8-byte page; output fills the reading that BLE
 * sensors also produce, so sensors.c merges both the same way.
 *
 * The official profiles were not read. Layouts follow two MIT-licensed open-source decoders (B):
 * openant devices/power_meter.py, heart_rate.py, bike_speed_cadence.py and common.py (device types, channel periods),
 * and StephenHidem/AntPlus Examples/WpfUsbStickApp/CustomAntDevice/BikeRadar.cs (radar pages 48/49, period 4084).
 * Check them against the profiles once downloaded. */
#ifndef OPENRIDE_ANTP_H
#define OPENRIDE_ANTP_H
#include <stdbool.h>
#include <stdint.h>
#include "sensor.h"

enum { ANTP_POWER = 11, ANTP_RADAR = 40, ANTP_HR = 120, ANTP_SPEED_CADENCE = 121, ANTP_CADENCE = 122, ANTP_SPEED = 123 };

/* Channel period in 1/32768 s for a device type, 0 for one this module does not decode. */
uint16_t antp_period(uint8_t device_type);

typedef struct {
    bool has_hr;
    uint16_t hr_bpm;
    bool has_power;              /* instantaneous power and, when not 0xFF, cadence (power page 0x10) */
    uint16_t power_w;
    bool has_cadence_rpm;
    uint8_t cadence_rpm;
    sensor_meas_t m;             /* cumulative wheel and crank counters, 1/1024 s event times, as BLE CSC gives them */
} antp_reading_t;

typedef struct { uint8_t threat, side; float range_m, closing_mps; } antp_target_t;   /* threat 0 = slot empty */
typedef struct { bool has; uint8_t first; antp_target_t t[4]; } antp_radar_page_t;   /* first: slot of t[0] (0 or 4) */

/* false for a page this profile does not use (common pages, other profiles' pages). */
bool antp_decode(uint8_t device_type, const uint8_t page[8], antp_reading_t *out);
bool antp_decode_radar(const uint8_t page[8], antp_radar_page_t *out);

#endif
