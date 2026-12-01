/* sensors thread (FIRMWARE §3.2): readings the sensor hub decoded (from hub) and, with OPENRIDE_BLE_SENSORS_57X, raw
 * notifications of the 57X's own BLE central (from ble) into one snapshot (core/sensors.c), the only writer of
 * snap_sensor_t and of the radar view. hal_ble reports sensors by kind, not by address, so a 57X BLE source is named by
 * its kind until the pairing records exist. The speed source's wheel also goes to fusion. */
#include <string.h>
#include "svc.h"
#include "hal_ble.h"
#include "sensors.h"

static sens_id_t ble_id(uint8_t kind) { return (sens_id_t){ SENS_BLE, { kind } }; }

void svc_sensors(void *arg)
{
    static sensors_t s;
    sensors_init(&s);
    svc_msg_t m;
    uint32_t last = 0;
    for (;;) {
        if (svc_recv(SVC_SENSORS, &m, 250)) {
            uint32_t now = rt_tick_get_millisecond();
            if (m.type == MSG_SENSOR_RX && m.len >= 1) {
                static const sens_ble_kind_t k[HAL_SENS_KINDS] = { SENS_BLE_HR, SENS_BLE_CSC, SENS_BLE_POWER };
                if (m.data[0] >= HAL_SENS_KINDS) continue;
                sens_id_t id = ble_id(m.data[0]);
                sensors_feed_ble(&s, &id, k[m.data[0]], m.data + 1, m.len - 1u, now);
            } else if (m.type == MSG_SENSOR_LINK && !m.data[1]) {
                sens_id_t id = ble_id(m.data[0]);
                sensors_link_down(&s, &id);
            } else if (m.type == MSG_SENSOR_READING && m.len == sizeof(sens_id_t) + sizeof(antp_reading_t)) {
                sens_id_t id;
                antp_reading_t r;
                memcpy(&id, m.data, sizeof id);
                memcpy(&r, m.data + sizeof id, sizeof r);
                sensors_feed_reading(&s, &id, &r, now);
            } else if (m.type == MSG_SENSOR_RADAR && m.len == sizeof(sens_id_t) + sizeof(radar_snap_t)) {
                sens_id_t id;
                radar_snap_t v;
                memcpy(&id, m.data, sizeof id);
                memcpy(&v, m.data + sizeof id, sizeof v);
                sensors_feed_radar(&s, &id, &v, now);
            } else if (m.type == MSG_SENSOR_DOWN && m.len == sizeof(sens_id_t)) {
                sens_id_t id;
                memcpy(&id, m.data, sizeof id);
                sensors_link_down(&s, &id);
            }
            if (s.wheel_new) {                         /* the speed source's wheel, BLE or ANT+, to fusion */
                uint8_t d[6];
                memcpy(d, &s.wheel_cum, 4);
                memcpy(d + 4, &s.wheel_evt, 2);
                svc_post(SVC_FUSION, MSG_WHEEL, d, sizeof d);
                s.wheel_new = false;
            }
            if (s.cad_new) {                           /* cadence: fusion's speed without a wheel (FIRMWARE §7.2) */
                float rpm = s.snap.cadence_rpm;
                svc_post(SVC_FUSION, MSG_CADENCE, &rpm, sizeof rpm);
                s.cad_new = false;
            }
            if (now - last < 250) continue;
        }
        uint32_t now = rt_tick_get_millisecond();
        last = now;
        snap_sensor_t sn;
        static radar_snap_t was;
        radar_snap_t v;
        sensors_get(&s, now, &sn, &v);
        snap_publish(&svc_snap_sensor, &sn, sizeof sn);
        snap_publish(&svc_snap_radar, &v, sizeof v);
        if (memcmp(&v, &was, sizeof v) && svc_post(SVC_BLE, MSG_RADAR, NULL, 0)) was = v;   /* RadarData: on change, <= 4/s */
    }
}
