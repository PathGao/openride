/* DeviceStatus (PROTOCOL §13.2): when to send it again, and the colour scheme on screen (color_scheme_now). */
#ifndef OPENRIDE_STATUS_H
#define OPENRIDE_STATUS_H
#include <stdbool.h>
#include "proto/openride/link/live.pb.h"

/* What the screen shows: DAY or NIGHT, never AUTO (AUTO on the link means an old firmware that did not say). */
openride_link_ColorScheme status_scheme_now(openride_link_ColorScheme setting, bool night_by_sun);

/* true when `now` differs from what was sent in a way the phone is told about: any field, except the battery by
 * whole percent (already whole) and free space by whole megabytes. `sent` becomes `now` when true. A new connection
 * resets `sent` with have = false so the first status always goes. */
typedef struct { openride_link_DeviceStatus sent; bool have; } status_t;
bool status_changed(status_t *s, const openride_link_DeviceStatus *now);

#endif
