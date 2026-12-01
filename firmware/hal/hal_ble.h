/* BLE, FIRMWARE §4 hal_ble and §8. Peripheral: the openride service of PROTOCOL §3 to the phone. Central:
 * heart rate, speed/cadence and power sensors, started only with OPENRIDE_BLE_SENSORS_57X (otherwise the sensor hub
 * connects them). Callbacks run in the BT RX thread: post, do not block. */
#ifndef OPENRIDE_HAL_BLE_H
#define OPENRIDE_HAL_BLE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { HAL_SENS_HR, HAL_SENS_CSC, HAL_SENS_POWER, HAL_SENS_KINDS } hal_sens_kind_t;

typedef struct {
    void (*phone_link)(bool up, uint16_t mtu);          /* up: encrypted, authenticated and TX subscribed; again with up
                                                           when the MTU grows on the same link */
    void (*phone_rx)(const uint8_t *b, size_t n);       /* one ATT write on RX = one fragment */
    void (*passkey)(uint32_t six_digits);               /* numeric comparison: show it, answer with hal_ble_passkey_confirm */
    void (*sensor_link)(hal_sens_kind_t k, bool up);
    void (*sensor_rx)(hal_sens_kind_t k, const uint8_t *b, size_t n);   /* measurement notification */
} hal_ble_cb_t;

int hal_ble_init(const hal_ble_cb_t *cb, const char *name);
int hal_ble_notify(const uint8_t *b, size_t n);         /* one fragment on TX; -EAGAIN when the stack is full */
void hal_ble_pairing_open(bool open);                   /* new bonds only while the 配对手机 menu is open */
void hal_ble_passkey_confirm(bool ok);
void hal_ble_scan_sensors(bool on);                     /* connect sensors advertising 0x180D, 0x1816, 0x1818 */

#endif
