/* sensors thread (FIRMWARE §3.2): BLE readings from ble and ANT+ pages from ant into one snapshot (core/sensors.c),
 * the only writer of snap_sensor_t and of the radar view. hal_ble reports sensors by kind, not by address, so a
 * BLE source is named by its kind until the pairing records exist. The speed source's wheel also goes to fusion. */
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
            } else if (m.type == MSG_ANT_PAGE && m.len == sizeof(sens_id_t) + 8) {
                sens_id_t id;
                memcpy(&id, m.data, sizeof id);
                sensors_feed_ant(&s, &id, m.data + sizeof id, now);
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
        radar_view_t rv;
        sensors_get(&s, now, &sn, &rv);
        static radar_snap_t was;
        radar_snap_t v;
        radar_snap(&rv, &v);
        snap_publish(&svc_snap_sensor, &sn, sizeof sn);
        snap_publish(&svc_snap_radar, &v, sizeof v);
        if (memcmp(&v, &was, sizeof v) && svc_post(SVC_BLE, MSG_RADAR, NULL, 0)) was = v;   /* RadarData: on change, <= 4/s */
    }
}
