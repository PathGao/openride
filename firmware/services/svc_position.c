/* sens, gnss and fusion threads (FIRMWARE §3.2, §7): bytes -> nmea -> fusion -> snap_pos_t. */
#include <string.h>
#include "svc.h"
#include "brake.h"
#include "copro.h"
#include "selftest.h"
#include "power.h"
#include "fusion.h"
#include "nmea.h"
#include "hal_sensors.h"
#include "hal_uart_gnss.h"

/* sens: the IMU feeds fusion (heading, standstill) and the brake detection (accessory events), the gauge the power
 * snapshot; baro readings go to fusion except while the speaker sounds (FIRMWARE §7). The IMU FIFO and baro
 * drivers return nothing yet. */
static volatile uint32_t baro_skipped;   /* readings dropped while the speaker sounded (debugger) */

void svc_sens(void *arg)
{
    bool imu = hal_imu_probe(), baro = hal_baro_probe(), fuel = hal_fuel_probe();
    rt_kprintf("sens: imu %d baro %d fuel %d charger %d\n", imu, baro, fuel, hal_charger_probe());
#ifdef OPENRIDE_PRODUCT_BOARD
    /* R4: on the product board a part that does not answer is broken; its thread already leaves it out */
    uint8_t broken = (uint8_t)((!imu) << ST_IMU | (!baro) << ST_BARO);
    if (broken) svc_post(SVC_UI, MSG_SELFTEST, &broken, 1);
#endif
    static power_t pwr;
    static brake_t br;
    brake_init(&br);
    uint32_t last_fuel = 0, fuel_every = 10000;
    svc_msg_t m;
    for (;;) {
        svc_recv(SVC_SENS, &m, imu ? 50 : 1000);
        uint32_t now = rt_tick_get_millisecond();
        if (fuel && (now - last_fuel >= fuel_every || !last_fuel)) {
            svc_power_view_t pw = { 0 };
            pw.known = hal_fuel_read(&pw.pct, &pw.mv);
            snap_publish(&svc_snap_power, &pw, sizeof pw);
            /* R2: under the cut-off for three readings while discharging: save and power off now. The charger's
             * state is not read yet, so a gauge reading counts as discharging. */
            if (pw.known && power_reading(&pwr, pw.mv, true)) svc_post(SVC_UI, MSG_REC_EVENT_POWER, NULL, 0);
            fuel_every = pw.known && pw.mv < POWER_CRITICAL_MV + 200 ? 2000 : 10000;   /* near the cut-off: 6 s to decide */
            last_fuel = now | 1;
        }
        if (imu) {
            static imu_sample_t s[32];   /* 896 B: on the 2 KB stack it left too little for an I2C error log */
            snap_pos_t p;
            snap_read(&svc_snap_pos, &p, sizeof p);
            size_t n = hal_imu_fifo_read(s, 32);
            for (size_t i = 0; i < n; i += 8)
                svc_post(SVC_FUSION, MSG_IMU, s + i, (n - i < 8 ? n - i : 8) * sizeof *s);
            for (size_t i = 0; i < n; i++) {
                /* x forward until fusion calibrates the mount angle (brake.h) */
                brake_edge_t e = brake_feed(&br, s[i].ax, p.speed_mps, s[i].t_ms);
                if (!e) continue;
                uint8_t d[5] = { e == BRAKE_START };
                uint32_t lv = brake_level(&br);
                memcpy(d + 1, &lv, 4);
                svc_post(SVC_BLE, MSG_BRAKE, d, sizeof d);
            }
        }
        float hpa;
        if (baro && hal_baro_read(&hpa)) {
            audio_view_t v;
            snap_read(&svc_snap_audio, &v, sizeof v);
            if (!audio_baro_ok(v, now)) baro_skipped++;   /* altitude interpolates over the gap */
            else svc_post(SVC_FUSION, MSG_BARO, &hpa, sizeof hpa);
        }
    }
}

static void gnss_rx(const uint8_t *b, size_t n, uint32_t t_ms)
{
    while (n) {
        size_t k = n > SVC_MSG_DATA ? SVC_MSG_DATA : n;
        svc_post(SVC_GNSS, MSG_GNSS_BYTES, b, k);
        b += k;
        n -= k;
    }
}

static uint32_t epoch_ms;
static void on_fix(void *ctx, const nmea_fix_t *fix)
{
    nmea_fix_t f = *fix;
    f.mono_ms = epoch_ms;                 /* time the bytes arrived, not the time they were parsed */
    svc_post(SVC_FUSION, MSG_FIX, &f, sizeof f);
}

/* The receiver is powered while Wi-Fi allows it (svc_snap_radio); core/copro resets or power-cycles it when it falls
 * silent (R1) and gives up after that, while fusion goes on with dead reckoning. Reconfiguring after a restart (PAIR
 * commands) waits for the LC29H manual. */
void svc_gnss(void *arg)
{
    static nmea_t p;
    static copro_t cp;
    nmea_init(&p);
    copro_init(&cp, &copro_gnss_cfg);
    bool uart = hal_gnss_open(115200, gnss_rx);
    rt_kprintf("gnss: %s\n", uart ? OPENRIDE_GNSS_UART : "replay source only");
    uint32_t failed = 0;
    svc_msg_t m;
    for (;;) {
        if (svc_recv(SVC_GNSS, &m, 250) && m.type == MSG_GNSS_BYTES) {
            epoch_ms = m.t_ms;
            copro_alive(&cp, m.t_ms);
            nmea_feed(&p, m.data, m.len, on_fix, NULL);
        }
        svc_radio_view_t r;
        snap_read(&svc_snap_radio, &r, sizeof r);
        uint32_t now = rt_tick_get_millisecond();
        copro_want(&cp, uart && r.gnss_allowed, now);
        copro_tick(&cp, now);
        hal_gnss_reset(copro_in_reset(&cp));
        hal_gnss_power(copro_power(&cp));
        svc_gnss_view_t v = { copro_power(&cp) };
        snap_publish(&svc_snap_gnss, &v, sizeof v);
        if (cp.failed != failed) {
            failed = cp.failed;
            uint8_t b = 1u << ST_GNSS;
            svc_post(SVC_UI, MSG_SELFTEST, &b, 1);
            rt_kprintf("gnss: receiver silent after reset and power cycle, given up\n");
        }
    }
}

void svc_fusion(void *arg)
{
    static fusion_t f;
    fusion_params_t prm;
    fusion_default_params(&prm);
    fusion_init(&f, &prm);
    svc_msg_t m;
    for (;;) {
        if (svc_recv(SVC_FUSION, &m, 1000)) {
            if (m.type == MSG_FIX) {
                nmea_fix_t fix;                  /* copied out: m.data is not 8-byte aligned */
                memcpy(&fix, m.data, sizeof fix);
                fusion_on_gnss(&f, &fix);
            } else if (m.type == MSG_WHEEL) {
                uint32_t revs;
                uint16_t evt;
                memcpy(&revs, m.data, 4);
                memcpy(&evt, m.data + 4, 2);
                fusion_on_wheel(&f, revs, evt);
            } else if (m.type == MSG_CADENCE || m.type == MSG_BARO) {
                float v;
                memcpy(&v, m.data, sizeof v);
                if (m.type == MSG_CADENCE) fusion_on_cadence(&f, m.t_ms, v);
                else fusion_on_baro(&f, m.t_ms, v);
            } else if (m.type == MSG_IMU) {
                imu_sample_t s[8];
                size_t n = m.len / sizeof *s;
                memcpy(s, m.data, n * sizeof *s);
                fusion_on_imu(&f, s, n);
            }
        }
        fusion_tick(&f, rt_tick_get_millisecond());
        snap_pos_t pos;
        fusion_get(&f, &pos);
        snap_publish(&svc_snap_pos, &pos, sizeof pos);
    }
}
