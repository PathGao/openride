/* FIT activity encoder and crash recovery, FIRMWARE §9.
 * Field numbers follow the public FIT Profile; no Garmin SDK code is used.
 * Messages: file_id, developer_data_id, field_description, device_info, event, record (1 Hz),
 * lap, session, activity. Developer fields: index 0 = position_source (fusion_state_t of the
 * record), then plugin fields numbered by first appearance of (source_id, key) (PROTOCOL D2). */
#ifndef OPENRIDE_FIT_H
#define OPENRIDE_FIT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "coach.h"
#include "snap.h"

#define FIT_MAX_DEV      16   /* developer fields per file, position_source included */
#define FIT_DEV_NAME_MAX 64   /* "<source_id>/<key>", same as the layout key after "plugin:" */

/* All callbacks return 0 on success. patch rewrites bytes already written (the header). sync makes everything written
 * so far survive a power cut (f_sync / fsync); NULL = the sink is not a file (tests, recovery into memory). */
typedef struct {
    int (*write)(void *ctx, const void *p, size_t n);
    int (*patch)(void *ctx, uint32_t off, const void *p, size_t n);
    void *ctx;
    int (*sync)(void *ctx);
} fit_sink_t;

/* Power-loss bound (RECORDING.md §4): during a ride the file is synced at least every FIT_SYNC_S seconds of ride time,
 * and at every lap and pause, so a sudden power cut loses at most the last FIT_SYNC_S seconds. */
#define FIT_SYNC_S 30

/* read returns the number of bytes read (short at end of file). */
typedef struct {
    size_t (*read)(void *ctx, uint32_t off, void *p, size_t n);
    void *ctx;
} fit_source_t;

typedef struct {
    int64_t  start_utc_ms;
    int32_t  tz_offset_s;      /* local time offset for activity.local_timestamp */
    uint32_t serial;
    uint16_t product;
    uint16_t sw_version_x100;  /* 0.1.0 -> 10 */
    uint16_t ftp_w;            /* 0 = no IF/TSS in the session */
} fit_file_info_t;

typedef struct { const char *source_id, *key, *units; float value; } fit_dev_field_t;

typedef struct {
    uint32_t start_ts, last_ts;      /* FIT time */
    uint32_t start_dist_cm, last_dist_cm;
    uint32_t timer_ms;
    uint32_t max_speed;              /* mm/s */
    uint64_t hr_sum, pw_sum;
    uint32_t hr_n, pw_n, max_hr, max_pw;
    bool     has_dist;
} fit_stats_t;

typedef struct {
    fit_sink_t sink;
    uint16_t crc;           /* CRC of the data section only, see fit_end */
    uint32_t data_size;
    int      err;
    fit_file_info_t info;
    fit_stats_t ses, lap;
    uint16_t laps;
    bool     running;
    uint32_t running_since; /* FIT time */
    uint32_t last_ts;
    uint32_t synced_ts;     /* FIT time of the last sync */
    coach_np_t np;
    uint8_t  n_dev;
    char     dev_name[FIT_MAX_DEV][FIT_DEV_NAME_MAX];
} fit_t;

int fit_begin(fit_t *e, const fit_file_info_t *info, fit_sink_t sink);
/* One record. Absent position (FUS_NO_FIX) and absent sensors are written as FIT invalid values. */
int fit_record(fit_t *e, const snap_pos_t *p, const snap_sensor_t *s, const fit_dev_field_t *extra, size_t n_extra);
/* Timer events: running = false for pause, true for resume. */
int fit_timer(fit_t *e, bool running, int64_t utc_ms);
int fit_lap(fit_t *e);
/* Final lap, session, activity, header size and both CRCs. */
int fit_end(fit_t *e);
/* Copy the complete messages of an unfinished file to sink and finish it like fit_end.
 * Returns 0, or <0 when src is not a FIT file. */
int fit_recover(fit_source_t src, fit_sink_t sink, uint16_t ftp_w);

uint16_t fit_crc(uint16_t crc, const void *p, size_t n);

#endif
