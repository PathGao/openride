/* Cues: which light edge animations and prompt sounds the ride's state asks for (design/light.md §5, ui.md §11).
 * The owner of the ride state (the ui thread, the simulator) calls cue_step with the current state; changes become
 * light operations for the light thread and prompts for the audio thread. Pure logic, no clock: everything is an
 * edge of the state, so the same state twice gives nothing.
 * Prompt choice per ui.md §11: 1 short = general (lap); 2 short = near turn; 3 short = off route, warnings;
 * 1 long = arrived, saved; low battery: 3 short, not muted by Settings.sound. The radar sounds (approaching: 1 short, fast: 3 short) are a proposal. */
#ifndef OPENRIDE_CUE_H
#define OPENRIDE_CUE_H
#include <stdbool.h>
#include <stdint.h>
#include "audio.h"
#include "light.h"

enum { CUE_RULE_NONE, CUE_RULE_HR, CUE_RULE_POWER };    /* data colour rule */
enum { CUE_NAV_NONE, CUE_NAV_ACTIVE, CUE_NAV_OFF_ROUTE, CUE_NAV_REROUTING, CUE_NAV_REROUTE_FAILED, CUE_NAV_ARRIVED,
       CUE_NAV_PAUSED, CUE_NAV_SELF, CUE_NAV_SELF_OFF };   /* ui_nav_t order */

typedef struct {
    uint8_t rec;              /* RecordingState: 0 stopped, 1 active, 2 paused, 3 auto paused */
    bool saving;
    uint16_t laps;            /* laps finished; an increase is a lap */
    uint8_t nav;              /* CUE_NAV_* */
    uint8_t turn_side;        /* Side of the next maneuver: 1 left, 2 right, else none */
    float turn_dist_m;        /* NaN: no maneuver ahead */
    uint8_t radar;            /* RadarThreat */
    uint8_t rule;             /* CUE_RULE_* */
    uint8_t zone;             /* 1.. ; 0 = the rule's sensor has no value */
    uint8_t shift;            /* ShiftDirection: 1 harder, 2 easier */
    bool fix;                 /* position known */
    bool dr;                  /* the position is dead reckoned (FIRMWARE §7.2 DR, DR_LOST) */
    uint8_t battery_pct;
    bool discharging;
    uint8_t sens_paired, sens_on;   /* bit per sensor: paired, connected */
    bool night;
} cue_in_t;

typedef struct { int16_t anim; bool stop; light_params_t p; } cue_light_t;
#define CUE_MAX_LIGHT 16
#define CUE_MAX_PROMPT 4
typedef struct {
    cue_light_t light[CUE_MAX_LIGHT];
    int n_light;
    uint8_t prompt[CUE_MAX_PROMPT];   /* audio_prompt_t */
    bool always[CUE_MAX_PROMPT];
    int n_prompt;
    bool night_changed;
} cue_out_t;

typedef struct {
    cue_in_t last;
    bool init;
    bool near_warned;         /* the near-turn sound of this maneuver went out */
} cue_t;

void cue_init(cue_t *c);
void cue_step(cue_t *c, const cue_in_t *in, cue_out_t *out);
/* The light thread's side: apply the operations. */
void cue_apply_light(const cue_out_t *out, light_t *l);
/* Turn blink period for a distance, design/light.md §5.6; 0 = farther than 300 m. */
int32_t cue_turn_period(float dist_m);

#endif
