/* I2C chips, FIRMWARE §4 hal_imu, hal_baro, hal_fuel, hal_charger (addresses: PROTOTYPE §3.3). Each probe returns
 * false when the chip does not answer with its ID; the dev board has none of them until the modules arrive
 * (PROTOTYPE §6.4). Register-level reading beyond the ID is not written yet. */
#ifndef OPENRIDE_HAL_SENSORS_H
#define OPENRIDE_HAL_SENSORS_H
#include <stdbool.h>
#include <stddef.h>
#include "fusion.h"

bool hal_imu_probe(void);                              /* LSM6DSV16X, 0x6A */
size_t hal_imu_fifo_read(imu_sample_t *s, size_t n);   /* 0 until the FIFO driver exists */
bool hal_baro_probe(void);                             /* BMP581, 0x46 */
bool hal_baro_read(float *hpa);
bool hal_fuel_probe(void);                             /* BQ27220, 0x55 */
bool hal_fuel_read(uint8_t *pct, uint16_t *mv);
bool hal_charger_probe(void);                          /* BQ25622E, 0x6B */

#endif
