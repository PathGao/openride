/* Coprocessor supervisor (FIRMWARE §13.1, robustness R1): GNSS (LC29H) and the sensor hub (nRF54L) each have their
 * own supply switch and reset line, and each gets one copro_t (Wi-Fi belongs to the SDK driver, port/sifli/wifi.c).
 * When a chip stops talking it is reset alone, then power-cycled alone, then given up on; the ride, the other chips
 * and the recording go on (the position falls back to dead reckoning; without the hub only the 57X's own BLE sensors
 * remain, with OPENRIDE_BLE_SENSORS_57X). The owner thread applies the levels after every step.
 *
 *   state    supply  reset   leaves on
 *   OFF      off     -       want on -> UP
 *   UP       on      off     alive: tries = 0; silent > silent_ms: tries 0 -> RESET, 1 -> CYCLE, >= 2 -> FAILED
 *   RESET    on      held    reset_ms later -> UP (tries = 1)
 *   CYCLE    off     -       cycle_ms later -> UP (tries = 2)
 *   FAILED   off     -       want off -> OFF (the next want on starts afresh)
 * want off from any state -> OFF. A chip that is quiet when idle (the hub with no sensor connected) asks for a probe
 * (copro_probe_due) after half of silent_ms; its reply counts as alive. Pure logic, times in ms. */
#ifndef OPENRIDE_COPRO_H
#define OPENRIDE_COPRO_H
#include <stdbool.h>
#include <stdint.h>

typedef enum { CP_OFF, CP_UP, CP_RESET, CP_CYCLE, CP_FAILED } copro_state_t;

typedef struct {
    uint32_t silent_ms;           /* no byte for this long while UP: stuck (counts from power-on, so it covers boot) */
    uint32_t reset_ms;            /* reset line held */
    uint32_t cycle_ms;            /* supply off */
    bool probe;                   /* quiet when idle: ask the owner to ping it */
} copro_cfg_t;

typedef struct {
    copro_cfg_t cfg;
    copro_state_t state;
    uint8_t tries;                /* recovery steps taken since it last answered */
    uint32_t since_ms;            /* last byte (UP) or start of the step (RESET, CYCLE) */
    uint32_t probed_ms;           /* last probe asked for in this silence */
    uint32_t failed;              /* times given up, for the owner's log */
} copro_t;

void copro_init(copro_t *c, const copro_cfg_t *cfg);
void copro_want(copro_t *c, bool on, uint32_t now);
void copro_alive(copro_t *c, uint32_t now);
void copro_tick(copro_t *c, uint32_t now);
static inline bool copro_power(const copro_t *c) { return c->state == CP_UP || c->state == CP_RESET; }
static inline bool copro_in_reset(const copro_t *c) { return c->state == CP_RESET; }
/* True once per half silence while UP and probing is configured; the owner sends a ping. */
bool copro_probe_due(copro_t *c, uint32_t now);

/* Settings per chip, proposals until measured on the board. */
extern const copro_cfg_t copro_gnss_cfg, copro_hub_cfg;

#endif
