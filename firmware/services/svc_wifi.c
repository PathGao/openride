/* wifi thread (FIRMWARE §3.2, §8.3): drives the module's Wi-Fi (AIC8800) through hal_wifi. core/wifi decides when
 * Wi-Fi may run (never during a ride, never together with GNSS); this thread turns its state into hal_wifi calls.
 *
 *   hw     meaning                          left on
 *   OFF    supply off (OFF event seen)      core/wifi wants power and GNSS is off -> up(gen), ON
 *   ON     up asked for this gen            core/wifi wants it off, or a new gen -> down, STOPPING
 *   STOP   down asked, supply maybe on      OFF event -> OFF
 * GNSS is allowed only in OFF, so the order of the two radios holds even while a down is still running. The port
 * may hold the chip powered from boot until its first OFF, hence the start in STOP.
 * Not written: who asks for a sync (MSG_WIFI_REQUEST comes only from the wifi_sync shell command yet: charging, the
 * App and the menu are to come) and the job arguments (which map pack, which ride files, the accounts). */
#include <stdlib.h>
#include <string.h>
#include "svc.h"
#include "wifi.h"
#include "hal_wifi.h"

typedef struct { uint8_t ev, job, ok; uint32_t gen; } wifi_hal_msg_t;

static void on_ev(hal_wifi_ev_t ev, uint32_t gen, uint8_t job, bool ok)
{
    wifi_hal_msg_t m = { (uint8_t)ev, job, ok, gen };
    svc_post(SVC_WIFI, MSG_WIFI_EV, &m, sizeof m);
}

static bool riding(void)
{
    rec_state_t rs;
    snap_read(&svc_snap_rec, &rs, sizeof rs);
    return rs != REC_IDLE;              /* SAVING too: Wi-Fi waits until the FIT file is closed */
}

static void hal_event(wifi_t *w, const wifi_hal_msg_t *h)
{
    wifi_ev_t e = { .gen = h->gen };
    if (h->ev == HAL_WIFI_UP) {
        e.type = h->ok ? WIFI_EV_READY : WIFI_EV_FAILED;
        if (!h->ok) rt_kprintf("wifi: driver did not come up, jobs dropped\n");
    } else {
        e.type = WIFI_EV_DONE;
        e.jobs = h->job;
        e.ok = h->ok;
    }
    wifi_step(w, &e);
}

void svc_wifi(void *arg)
{
    static wifi_t w;
    wifi_init(&w);
    bool have = hal_wifi_open(on_ev), was_riding = riding();
    enum { HW_OFF, HW_ON, HW_STOP } hw = have ? HW_STOP : HW_OFF;
    uint32_t up_gen = 0;
    uint8_t sent_job = 0;
    rt_kprintf("wifi: %s\n", have ? "AIC8800 (SDIO)" : "none in this build");
    svc_msg_t m;
    for (;;) {
        if (svc_recv(SVC_WIFI, &m, 100)) {
            if (m.type == MSG_WIFI_REQUEST && have) {
                wifi_ev_t e = { WIFI_EV_REQUEST, m.data[0], riding(), false, 0 };
                wifi_step(&w, &e);
            } else if (m.type == MSG_WIFI_EV) {
                wifi_hal_msg_t h;
                memcpy(&h, m.data, sizeof h);
                if (h.ev == HAL_WIFI_OFF) hw = HW_OFF;
                else {
                    if (h.ev == HAL_WIFI_DONE) sent_job = 0;     /* the same job may be asked for again */
                    hal_event(&w, &h);
                }
            }
        }
        bool r = riding();
        if (r != was_riding) {
            wifi_ev_t e = { .type = r ? WIFI_EV_RIDE_START : WIFI_EV_RIDE_END };
            wifi_step(&w, &e);
            was_riding = r;
        }
        /* Wi-Fi only after GNSS is really off; GNSS allowed only after the supply is off */
        svc_gnss_view_t g;
        snap_read(&svc_snap_gnss, &g, sizeof g);
        if (hw == HW_ON && (!wifi_power(&w) || up_gen != w.gen)) {
            hal_wifi_down();
            hw = HW_STOP;
        } else if (hw == HW_OFF && wifi_power(&w) && !g.powered) {
            hal_wifi_up(w.gen);
            up_gen = w.gen;
            sent_job = 0;
            hw = HW_ON;
        }
        if (hw == HW_ON && w.state == WIFI_ACTIVE && w.running && w.running != sent_job) {
            hal_wifi_job(w.gen, w.running);
            sent_job = w.running;
        }
        svc_radio_view_t v = { wifi_gnss_allowed(&w) && hw == HW_OFF };
        snap_publish(&svc_snap_radio, &v, sizeof v);
        uint8_t failed = wifi_take_failed(&w);
        if (failed) rt_kprintf("wifi: jobs 0x%x did not finish\n", failed);
    }
}

/* DevKit test (DEVKIT-TEST W1): `wifi_sync 1` map, 2 upload, 4 OTA, or a sum. */
static int wifi_sync(int argc, char **argv)
{
    uint8_t jobs = argc > 1 ? (uint8_t)atoi(argv[1]) : WIFI_JOB_MAP;
    return svc_post(SVC_WIFI, MSG_WIFI_REQUEST, &jobs, 1) ? 0 : -1;
}
MSH_CMD_EXPORT(wifi_sync, ask for Wi-Fi jobs: 1 map 2 upload 4 OTA);
