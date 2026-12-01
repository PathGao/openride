/* model thread (FIRMWARE §3.2): the ride model once a second from the sensor and position snapshots. CP/W'/FTP,
 * the drivetrain and the stored cadence habit come with Settings (PROTOCOL §13.9), which the device does not store
 * yet: until then no W'bal, no zones, and shift advice gives a direction without a gear. No route profile yet,
 * so no grade ahead. */
#include <math.h>
#include "svc.h"
#include "model.h"

void svc_model(void *arg)
{
    static model_t md;
    model_params_t p = { 0 };
    model_init(&md, &p);
    svc_msg_t m;
    for (;;) {
        svc_recv(SVC_MODEL, &m, 1000);
        snap_sensor_t s;
        snap_pos_t pos;
        snap_read(&svc_snap_sensor, &s, sizeof s);
        snap_read(&svc_snap_pos, &pos, sizeof pos);
        model_in_t in = { .has_power = s.present & SNAP_HAS_POWER, .has_cadence = s.present & SNAP_HAS_CADENCE,
                          .has_speed = pos.state != FUS_NO_FIX, .power_w = s.power_w, .cadence_rpm = s.cadence_rpm,
                          .speed_mps = pos.speed_mps, .grade_pct = NAN, .grade_ahead_pct = NAN };
        model_out_t o;
        model_step(&md, &in, &o);
        svc_model_view_t v = { o.dir };
        snap_publish(&svc_snap_model, &v, sizeof v);
    }
}
