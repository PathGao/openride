/* Phone recording replay, RECORDING.md version 1. The .orrec.zip is unpacked by the caller (PC tools);
 * this module parses meta.json timing and the per-stream lines, and merges streams by t_ns. */
#ifndef OPENRIDE_RECORDING_H
#define OPENRIDE_RECORDING_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RCD_FORMAT_VERSION 1

typedef enum { RCD_LOCATION, RCD_NMEA, RCD_IMU, RCD_BARO, RCD_BLE, RCD_EVENT, RCD_KINDS } rcd_kind_t;
typedef enum { RCD_ACC, RCD_GYRO, RCD_MAG, RCD_ACC_U, RCD_GYRO_U, RCD_MAG_U } rcd_imu_kind_t;

#define RCD_TEXT_MAX 128

typedef struct {
    rcd_kind_t kind;
    int64_t t_ns;                 /* elapsedRealtimeNanos time base */
    union {
        struct { double lat, lon; float alt_m, h_acc_m, v_acc_m, speed_mps, bearing_deg; bool bearing_valid; } loc;
        struct { rcd_imu_kind_t kind; float x, y, z; } imu;
        struct { float hpa; } baro;
        /* garmin: both UUIDs are 6a4eXXXX-667b-11e3-949a-0800200c9a66 and service/chr hold XXXX (Varia radar,
         * RECORDING.md); otherwise 16-bit SIG UUIDs */
        struct { uint16_t service, chr; bool garmin; uint8_t len; uint8_t data[64]; } ble;
        char text[RCD_TEXT_MAX];  /* NMEA sentence or event name */
    } u;
} rcd_event_t;

typedef struct { int64_t start_utc_ms, start_elapsed_ns; int version; } rcd_meta_t;

/* 0 on success; -1 if format/version is not openride-recording v1 or the anchors are missing. */
int rcd_parse_meta(const char *json, rcd_meta_t *out);
int64_t rcd_utc_ms(const rcd_meta_t *m, int64_t t_ns);

/* One line of the file for `kind` (without or with trailing CR/LF).
 * 1 = event parsed, 0 = header or blank line, -1 = malformed. Empty numeric cells parse as NaN. */
int rcd_parse_line(rcd_kind_t kind, const char *line, rcd_event_t *ev);

/* Merge: each source yields lines of one stream; rcd_next returns the earliest pending event. */
typedef struct {
    rcd_kind_t kind;
    const char *(*next_line)(void *ctx);   /* NULL at end of stream */
    void *ctx;
    rcd_event_t pending;
    bool has, done;
    uint32_t bad_lines;
} rcd_source_t;

/* 1 = *ev filled, 0 = all streams exhausted. Malformed lines are skipped and counted. */
int rcd_next(rcd_source_t *src, size_t n, rcd_event_t *ev);

#endif
