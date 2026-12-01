#include "replay.h"
#include <math.h>
#include <string.h>

void replay_init(replay_t *r, const rcd_meta_t *meta, fusion_t *fus, sensors_t *sens)
{
    *r = (replay_t){ .meta = *meta, .fus = fus, .sens = sens };
}

uint32_t replay_ms(const replay_t *r, int64_t t_ns) { return (uint32_t)((t_ns - r->meta.start_elapsed_ns) / 1000000); }

bool replay_feed(replay_t *r, const rcd_event_t *ev)
{
    uint32_t ms = replay_ms(r, ev->t_ns);
    switch (ev->kind) {
    case RCD_LOCATION: {
        nmea_fix_t f = { .mono_ms = ms, .utc_ms = rcd_utc_ms(&r->meta, ev->t_ns), .valid = true,
                         .lat = ev->u.loc.lat, .lon = ev->u.loc.lon, .alt_m = ev->u.loc.alt_m, .alt_valid = !isnan(ev->u.loc.alt_m),
                         .speed_mps = ev->u.loc.speed_mps, .course_deg = ev->u.loc.bearing_deg,
                         .hdop = isnan(ev->u.loc.h_acc_m) ? 9 : ev->u.loc.h_acc_m / 4, .sats = 12, .cn0_avg = 38 };
        fusion_on_gnss(r->fus, &f);
        return true;
    }
    case RCD_IMU:
        if (ev->u.imu.kind == RCD_ACC) {
            r->acc[0] = ev->u.imu.x; r->acc[1] = ev->u.imu.y; r->acc[2] = ev->u.imu.z;
            r->have_acc = true;
        } else if (ev->u.imu.kind == RCD_GYRO && r->have_acc) {
            imu_sample_t s = { ms, r->acc[0], r->acc[1], r->acc[2], ev->u.imu.x, ev->u.imu.y, ev->u.imu.z };
            fusion_on_imu(r->fus, &s, 1);
        }
        return true;
    case RCD_BARO:
        fusion_on_baro(r->fus, ms, ev->u.baro.hpa);
        return true;
    case RCD_BLE: {
        sens_id_t id = { SENS_BLE, { (uint8_t)ev->u.ble.service, (uint8_t)(ev->u.ble.service >> 8), ev->u.ble.garmin } };
        int k = ev->u.ble.garmin ? (ev->u.ble.chr == 0x3203 ? SENS_BLE_RADAR_V1 : -1)
              : ev->u.ble.chr == 0x2a37 ? SENS_BLE_HR : ev->u.ble.chr == 0x2a5b ? SENS_BLE_CSC : ev->u.ble.chr == 0x2a63 ? SENS_BLE_POWER : -1;
        if (k >= 0) sensors_feed_ble(r->sens, &id, (sens_ble_kind_t)k, ev->u.ble.data, ev->u.ble.len, ms);
        if (r->sens->wheel_new) {
            fusion_on_wheel(r->fus, r->sens->wheel_cum, r->sens->wheel_evt);
            r->sens->wheel_new = false;
        }
        if (r->sens->cad_new) {
            fusion_on_cadence(r->fus, ms, r->sens->snap.cadence_rpm);
            r->sens->cad_new = false;
        }
        return true;
    }
    default:
        return false;
    }
}
