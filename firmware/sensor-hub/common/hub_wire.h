/* One MainMsg or HubMsg per HUB_FRAME_MSG frame (docs/SENSOR-HUB.md §3). Shared by the hub and the main-side client. */
#ifndef OPENRIDE_HUB_WIRE_H
#define OPENRIDE_HUB_WIRE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "hub_frame.h"
#include "openride/hub/hub.pb.h"

#define HUB_WIRE_MAX (HUB_FRAME_MAX + HUB_FRAME_OVERHEAD)

/* Whole frame into out; bytes written, 0 when it does not fit. */
size_t hub_wire_main(const openride_hub_MainMsg *m, uint8_t *out, size_t cap);
size_t hub_wire_hub(const openride_hub_HubMsg *m, uint8_t *out, size_t cap);
/* A received HUB_FRAME_MSG payload; false when it does not decode. */
bool hub_wire_read_main(const uint8_t *p, size_t n, openride_hub_MainMsg *m);
bool hub_wire_read_hub(const uint8_t *p, size_t n, openride_hub_HubMsg *m);

#endif
