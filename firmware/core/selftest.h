/* Boot self-test (FIRMWARE §13.2, robustness R4): each part is checked on its own; a broken one turns off only what
 * needs it and says so, everything else runs as usual. The thread that owns a part already leaves it out when its
 * probe fails, so there is no second on/off flag here: this header only names the parts for the MSG_SELFTEST bit
 * mask and the banners (ui_selftest). Storage keeps its own state machine and banner (core/storage.h, ui.md §3.2).
 *
 *   part      check (port)                                  turned off when broken
 *   IMU       WHO_AM_I of LSM6DSV16X                        motion wake, gyro in dead reckoning, brake events
 *   BARO      chip id of BMP581                             barometric altitude, grade and ascent (GNSS altitude instead)
 *   GNSS      NMEA within copro's silence limit after power-on    own position (the phone's PhoneLocation instead)
 *   ANT       the sensor hub answers (core/copro, GetInfo)  hub sensors: ANT+, and BLE unless OPENRIDE_BLE_SENSORS_57X
 *   STORAGE   card answers and sector 0 reads               recording, maps, logs */
#ifndef OPENRIDE_SELFTEST_H
#define OPENRIDE_SELFTEST_H

typedef enum { ST_IMU, ST_BARO, ST_GNSS, ST_ANT, ST_STORAGE, ST_N } selftest_part_t;

#endif
