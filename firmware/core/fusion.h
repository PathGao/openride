/* Position fusion state machine and dead reckoning, FIRMWARE §7.2.
 * Events: A good GNSS epoch, B bad epoch or 1.5 s without one, C bad for 2 s, D dead reckoning over
 * its limit, E rejoin done, F GNSS and DR disagree during rejoin, G phone location, H phone location
 * stale or gone. Guards: NO_FIX, PHONE and DR_LOST jump straight to GNSS; only DR enters REJOIN, and only
 * on epochs that agree with each other and with the reckoned position (DR jumps to GNSS when steady epochs
 * keep disagreeing). Speed while reckoning, best first: wheel (speed sensor, or a power meter's wheel data via
 * sensors), cadence x learnt metres per crank revolution, coasting model, last speed held (IMU only). */
#ifndef OPENRIDE_FUSION_H
#define OPENRIDE_FUSION_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "geo.h"
#include "nmea.h"
#include "snap.h"

typedef struct {
    uint32_t t_ms;          /* monotonic */
    float ax, ay, az;       /* m/s^2, includes gravity */
    float gx, gy, gz;       /* rad/s */
} imu_sample_t;

typedef struct {
    uint32_t mono_ms;
    int64_t  utc_ms;
    double   lat, lon;
    float    hacc_m;
} phone_loc_t;

/* Proposals; real thresholds come from field tests (FIRMWARE §7.2, Q7). */
typedef struct {
    float    hdop_max;          /* 2.5 */
    uint8_t  sats_min;          /* 6 */
    float    cn0_min;           /* 25 dB-Hz */
    uint8_t  good_n;            /* 3 consecutive good epochs */
    uint32_t bad_to_dr_ms;      /* 2000 (event C) */
    uint32_t epoch_ms;          /* 1000: GNSS output interval; a missing epoch is bad from when it was due */
    uint32_t epoch_gap_ms;      /* 1500: no epoch for this long counts as B (jitter margin over epoch_ms) */
    float    dr_max_m;          /* 5000 (Q7), waived only while reckoning along the route (on_route) */
    uint32_t dr_nowheel_max_ms; /* 60000: DR on last GNSS speed only */
    uint32_t rejoin_ms;         /* 3000 (T) */
    float    rejoin_diverge_m;  /* 50 (F) */
    float    heading_min_mps;   /* 1.5: below this the heading freezes */
    float    wheel_circ_m;      /* user setting, 2.105 for 700x25c */
    bool     wheel_autocal;     /* calibrate circumference from GNSS distance */
    uint32_t phone_stale_ms;    /* 5000 (H) */
    float    route_snap_m;      /* 30: within this at DR entry -> advance along the route */
    float    road_snap_m;       /* 20: map road within this and within 30 deg of the heading -> snap onto it */
    uint8_t  disagree_n;        /* 8: steady epochs this far from DR in a row -> trust GNSS, jump */
} fusion_params_t;

/* Where the reckoning speed comes from (FIRMWARE §7.2), best first; derived each time, not stored. */
typedef enum { FUS_SPD_WHEEL, FUS_SPD_CADENCE, FUS_SPD_COAST, FUS_SPD_IMU } fusion_speed_t;

/* Road geometry near a point, for map matching without a route (the vector map module provides it).
 * Fills up to max polylines whose storage stays valid until the next call; returns how many. */
#define FUSION_ROADS_MAX 8
typedef size_t (*fusion_roads_fn)(void *ctx, geo_pt_t near, float radius_m, route_t *out, size_t max);

void fusion_default_params(fusion_params_t *p);

typedef struct {
    fusion_params_t prm;
    fusion_state_t state;
    uint32_t now_ms;
    /* published position */
    geo_pt_t pos;
    float    alt_m, speed_mps, hacc_m;
    float    heading_deg;       /* current estimate */
    float    heading_pub;       /* last heading while fast enough; published when frozen */
    bool     alt_valid, heading_valid;
    double   dist_m;
    int64_t  utc_base_ms;
    uint32_t mono_base_ms;
    /* GNSS bookkeeping */
    uint8_t  good_count;
    uint32_t last_epoch_ms, bad_since_ms;
    bool     bad_timing, have_last_fix;
    nmea_fix_t last_fix;
    /* dead reckoning */
    geo_pt_t dr_pos;
    double   dr_dist_m;
    uint32_t dr_start_ms, dr_last_ms;
    float    dr_err_m;
    const route_t *route;
    bool     on_route, on_road;
    double   route_along_m;
    double   route_hint_m;      /* progress from the last fix or reckoning on the route, -1 unknown */
    uint32_t route_wrong_dir_ms;
    uint32_t meas_ms;           /* last time a measured speed (wheel, pedalling cadence) or a standstill drove DR */
    float    v_hold;            /* speed before the last standstill, for IMU-only reckoning */
    fusion_roads_fn roads;
    void    *roads_ctx;
    /* rejoin */
    uint32_t rejoin_start_ms, rejoin_len_ms;
    uint8_t  disagree_count;
    /* heading from the gyro */
    float    up[3];
    bool     up_init;
    float    gyro_bias;         /* rad/s about the vertical */
    uint8_t  bias_n;            /* GNSS course updates of gyro_bias so far, capped */
    float    gyro_acc;          /* integrated yaw since the last fix, rad, counterclockwise */
    uint32_t imu_last_ms;
    float    acc_mean, acc_dev;  /* |a| and its mean deviation: vibration tells riding from standing */
    uint32_t quiet_since;
    bool     still;              /* IMU quiet for 1 s and no speed source says moving */
    /* cadence */
    float    cad_rpm, gear_m;    /* gear_m: metres per crank revolution, learnt while the speed is known */
    uint32_t cad_ms;
    bool     cad_seen;
    /* barometer */
    bool     baro_ok, baro_off_ok;
    float    baro_alt, baro_off; /* altitude from pressure; GNSS altitude minus it, learnt in GNSS */
    float    grade, grade_alt;   /* rise over run of the last 20 m */
    double   grade_d;
    /* wheel */
    bool     wheel_seen;
    uint32_t wheel_revs, wheel_ms, wheel_rev_ms;
    uint16_t wheel_evt;
    float    wheel_speed;
    double   cal_gnss_m, cal_revs;
    double   wheel_since_fix_m;  /* wheel travel since the last good epoch, replayed when GNSS drops */
    /* phone */
    bool     phone_valid;
    phone_loc_t phone;
} fusion_t;

void fusion_init(fusion_t *f, const fusion_params_t *p);
void fusion_on_gnss(fusion_t *f, const nmea_fix_t *fix);   /* feed invalid epochs too: they drive B and C */
void fusion_on_imu(fusion_t *f, const imu_sample_t *s, size_t n);
void fusion_on_wheel(fusion_t *f, uint32_t cum_revs, uint16_t last_evt_1024s);
void fusion_on_cadence(fusion_t *f, uint32_t now_ms, float rpm);   /* every reading; silent 3 s = no cadence */
void fusion_on_baro(fusion_t *f, uint32_t now_ms, float hpa);
float fusion_baro_alt_m(float hpa);   /* standard atmosphere; fusion adds the GNSS offset it learns */
void fusion_set_roads(fusion_t *f, fusion_roads_fn fn, void *ctx);  /* NULL: no road geometry */
fusion_speed_t fusion_speed_source(const fusion_t *f);
void fusion_on_phone(fusion_t *f, const phone_loc_t *loc);  /* NULL: phone location gone (H) */
/* On each route change, not every tick (NULL: no route). Reckoning along the old route ends there and goes on
 * under DR's limits: the new route is only joined at the next tunnel entry. */
void fusion_set_route(fusion_t *f, const route_t *r);
void fusion_tick(fusion_t *f, uint32_t now_ms);             /* at least 1 Hz: epoch gaps, phone staleness, DR without wheel */
fusion_state_t fusion_get(const fusion_t *f, snap_pos_t *out);
/* FIRMWARE §7.2 projection to openride_link_LocationSource. NO_FIX gives UNSPECIFIED: send no DeviceLocation. */
int fusion_location_source(fusion_state_t s);
/* DeviceStatus.gnss_fix: GNSS has a fix (GNSS, REJOIN). The phone sends PhoneLocation while it is false. */
bool fusion_gnss_fix(fusion_state_t s);

#endif
