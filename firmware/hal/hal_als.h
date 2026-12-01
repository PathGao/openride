/* Ambient light sensor, FIRMWARE §4 hal_als: I2C, window at the nameplate facing the rider, read by the light
 * thread with the light edge blanked. The part is not chosen yet (BOM): the SF32 port answers false until it is. */
#ifndef OPENRIDE_HAL_ALS_H
#define OPENRIDE_HAL_ALS_H
#include <stdbool.h>

bool hal_als_init(void);
bool hal_als_read_lux(float *lux);

#endif
