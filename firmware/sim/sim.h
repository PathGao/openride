/* PC simulator pieces. sim_world.c: a synthetic street grid and route, the phone's map frames painted
 * from it, the screenshot fixtures and the synthetic replay. sim_replay.c: RECORDING.md replay into
 * core (fusion, nav, rec) and the ride numbers the device's rec service will compute. */
#ifndef OPENRIDE_SIM_H
#define OPENRIDE_SIM_H
#include <stdbool.h>
#include <stdint.h>
#include "ui.h"
#include "geo.h"
#include "light.h"
#include "model.h"

/* world */
extern const ui_pt_t sim_origin;
#define SIM_ROUTE_N 6
const geo_pt_t *sim_route(void);
void sim_set_route(ui_model_t *m);
/* Paint a north-up 512x512 frame around c as the phone would send it. */
void sim_paint_frame(ui_map_frame_t *f, ui_pt_t c, float m_per_px);
/* The route's grade every MODEL_SEG_M (made up: the street grid is flat), and the plan of it for rider p on the side
 * bar, replanned from done_m with W'bal wbal_j as the device does every segment or 30 s. */
int sim_route_segs(model_seg_t *seg, int max);
void sim_plan(ui_model_t *m, const model_params_t *p, double done_m, double wbal_j);
extern const model_params_t sim_rider_light, sim_rider_heavy;
/* Next turn along the route from `along_m`: type, distance and road. false after the last one. */
bool sim_next_turn(double along_m, int *type, float *dist_m, const char **road);

/* Load the full Chinese table for a panel `w` px wide from dir (ui_font_cn16.bin, or ui_font_cn21a.bin + b.bin). */
bool sim_load_full_font(const char *dir, int w);

/* OSM vector map (sim_map.c): open a Mapsforge .map; sim_map_draw is the ui_map_vec_fn hook. The model gives
 * heading-up and the day/night palette. */
bool sim_map_open(const char *path, const ui_model_t *m);
bool sim_map_draw(void *ctx, ui_pt_t center, float m_per_px, hal_img_t *canvas);

/* fixtures: the numbers of docs/design/mockups */
void sim_fixture(ui_model_t *m);
int sim_write_replay(const char *dir);                 /* synthetic RECORDING.md v1 files, 0 on success */

/* replay */
typedef struct sim_replay sim_replay_t;
sim_replay_t *sim_replay_open(const char *dir);
/* Feed everything up to t_s seconds after the start; false at the end of the recording. */
bool sim_replay_run(sim_replay_t *r, double t_s, ui_model_t *m, rec_t *rec, ui_t *u, uint32_t now_ms);
/* Recording actions the UI asked for that the ride numbers depend on (lap). */
void sim_replay_actions(sim_replay_t *r, const rec_actions_t *a, ui_model_t *m, ui_t *u, uint32_t now_ms);

/* light edge picture (sim_light.c): the device front with the soft light edge and the sw x sh screen copied in 1:1.
 * 240x320 gives 342x534, 320x480 (the longer 3.5" body) 456x765; SIM_LIGHT_MAX bounds both. */
#define SIM_LIGHT_MAX (456 * 765 * 3)
void sim_light_size(int sw, int sh, int *w, int *h);
void sim_light_render(const light_px_t f[LIGHT_NL], int layout, float scale, bool night, int sw, int sh,
                      const uint16_t *screen /* NULL: dark */, uint8_t *rgb /* w * h * 3 from sim_light_size */);

/* ui_banner ids the simulator raises as the owner. */
enum { SIM_ID_LAYOUT = 1, SIM_ID_LAP, SIM_ID_START };

#endif
