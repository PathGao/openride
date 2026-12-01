/* Synthetic tunnel rides written as RECORDING.md v1 files (FIRMWARE §7.2): the truth path, GNSS rows that stop in
 * the tunnel and come back late and jumpy at the exit, IMU with vibration and gyro bias, barometer, and BLE speed,
 * cadence or power-meter wheel data. test_fusion replays them from memory, the simulator's --make-tunnel writes
 * firmware/sim/replay/tunnel/ with it. Deterministic: the same spec gives the same bytes. */
#ifndef OPENRIDE_TUNNEL_RIDE_H
#define OPENRIDE_TUNNEL_RIDE_H
#include <stdbool.h>
#include <stdio.h>
#include "geo.h"
#include "recording.h"

#define RIDE_MAX_S 1200

typedef struct {
    route_t path;               /* what the rider follows */
    double v;                   /* cruising speed, m/s */
    double tunnel_from_m, tunnel_to_m;   /* along the path */
    double stop_at_m;           /* > 0: stop here for stop_s */
    int    stop_s;
    int    reacq_s;             /* no fix this long after the exit */
    int    multipath_s;         /* then fixes this long that look fine but jump 60-150 m */
    double grade;               /* rise per metre along the whole path */
    float  gyro_bias;           /* rad/s about the vertical */
    double circ_m;              /* the real wheel circumference; 0 = 2.105, the device's default setting */
    bool   wheel, power_wheel, cadence;   /* BLE: CSC wheel; power meter with wheel and crank data; pedalling
                                           * (crank data in the CSC, or in the power meter when there is one) */
    int    imu_hz;
    bool   no_imu;              /* the IMU failed its self-test (FIRMWARE §13.2): no IMU lines */
    int    end_s;               /* ride length */
} ride_spec_t;

typedef struct {
    int n;                      /* seconds */
    geo_pt_t pos[RIDE_MAX_S];
    float alt[RIDE_MAX_S];
    bool tunnel[RIDE_MAX_S];    /* inside the tunnel at this second */
    int exit_s;                 /* first second out of the tunnel */
} ride_truth_t;

/* Output: one FILE per stream (dir), or memory buffers. */
typedef struct {
    FILE *fp[RCD_KINDS];
    char *buf[RCD_KINDS];
    size_t len[RCD_KINDS], cap[RCD_KINDS];
    char meta[512];
} ride_out_t;

#define RIDE_T0_NS 1000000000000LL

/* Path helpers: start at o heading `brg`, add straights and arcs, at most `max` points. */
typedef struct { geo_pt_t *pts; size_t n, max; double brg; } ride_path_t;
void ride_path_start(ride_path_t *p, geo_pt_t *buf, size_t max, geo_pt_t o, double brg);
void ride_path_straight(ride_path_t *p, double m);
void ride_path_arc(ride_path_t *p, double radius_m, double turn_deg);   /* + right, - left */

/* Writes the ride into `out` (files must be open, or buffers zeroed); fills truth. */
void ride_write(const ride_spec_t *s, ride_out_t *out, ride_truth_t *truth);
void ride_out_free(ride_out_t *o);
/* Write the RECORDING.md files into dir; 0 on success. */
int ride_write_dir(const ride_spec_t *s, const char *dir, ride_truth_t *truth);

#endif
