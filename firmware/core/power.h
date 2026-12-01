/* Battery cut-off guard (FIRMWARE §11.1, robustness R2). The 3 % card counts down 30 s (ui.md §10), but a cold or worn
 * battery can sag from there to the protection cut-off in less. When the gauge's voltage stays under
 * POWER_CRITICAL_MV while discharging, the owner sends REC_EV_POWER_OFF at once: rec saves and closes the FIT file,
 * then powers off (core/rec.h). Short dips under load (speaker, Wi-Fi start) do not count: POWER_CRITICAL_N readings
 * in a row are needed. Pure logic. */
#ifndef OPENRIDE_POWER_H
#define OPENRIDE_POWER_H
#include <stdbool.h>
#include <stdint.h>

/* Proposal until the cell's datasheet is in (BOM Q11): 3.0 V protection cut-off + 0.4 V for the save and the sag. */
#define POWER_CRITICAL_MV 3400
#define POWER_CRITICAL_N 3

typedef struct { uint8_t low; bool fired; } power_t;

/* One gauge reading. True exactly once per discharge when the shutdown has to start now; charging re-arms it. */
bool power_reading(power_t *p, uint16_t mv, bool discharging);

#endif
