/* hal_sensors: chip ID probes on I2C1 (PA30/PA31, DevKit PA22/PA23; PROTOTYPE §6.4). Only the ID check is written; FIFO, pressure,
 * gauge and charger register work waits for the modules. BQ27220 and BQ25622E have no ID register checked yet:
 * an ACK at the address counts as present (to verify against their manuals). */
#include <rtthread.h>
#include <rtdevice.h>
#include "hal_sensors.h"

static struct rt_i2c_bus_device *bus;

static bool rd(uint8_t addr, uint8_t reg, uint8_t *v, size_t n)
{
    if (!bus && !(bus = (struct rt_i2c_bus_device *)rt_device_find("i2c1"))) return false;
    struct rt_i2c_msg m[2] = {
        { .addr = addr, .flags = RT_I2C_WR, .buf = &reg, .len = 1 },
        { .addr = addr, .flags = RT_I2C_RD, .buf = v, .len = n },
    };
    return rt_i2c_transfer(bus, m, 2) == 2;
}

static bool id_is(uint8_t addr, uint8_t reg, uint8_t id) { uint8_t v; return rd(addr, reg, &v, 1) && v == id; }

bool hal_imu_probe(void) { return id_is(0x6A, 0x0F, 0x70); }     /* LSM6DSV16X WHO_AM_I */
size_t hal_imu_fifo_read(imu_sample_t *s, size_t n) { return 0; }
bool hal_baro_probe(void) { return id_is(0x46, 0x01, 0x50); }    /* BMP581 CHIP_ID */
bool hal_baro_read(float *hpa) { return false; }
bool hal_fuel_probe(void) { uint8_t v[2]; return rd(0x55, 0x2C, v, 2); }   /* StateOfCharge() */
bool hal_fuel_read(uint8_t *pct, uint16_t *mv)
{
    uint8_t s[2], u[2];
    if (!rd(0x55, 0x2C, s, 2) || !rd(0x55, 0x08, u, 2)) return false;   /* StateOfCharge(), Voltage() */
    *pct = s[0];
    *mv = (uint16_t)(u[0] | u[1] << 8);
    return true;
}
bool hal_charger_probe(void) { uint8_t v; return rd(0x6B, 0x38, &v, 1); }
