/* CSV export: the same record stream as the FIT file, one row per second, fixed columns with
 * units in the names (FIRMWARE §9). Absent values are empty cells, never 0. Plugin fields are
 * only in FIT (developer fields). */
#ifndef OPENRIDE_CSV_H
#define OPENRIDE_CSV_H
#include <stddef.h>
#include "snap.h"

/* Both return the length written (without the terminating 0), or 0 if cap is too small. */
size_t csv_header(char *buf, size_t cap);
size_t csv_row(char *buf, size_t cap, const snap_pos_t *p, const snap_sensor_t *s);
/* Name used in the position_source column (and in AGENTS.md). */
const char *csv_source_name(fusion_state_t st);

#endif
