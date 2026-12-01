#include "model.h"
#include <math.h>
#include <string.h>

enum { DIR_NONE = 0, DIR_HARDER = 1, DIR_EASIER = 2 };              /* ShiftDirection */
enum { SRC_UNKNOWN = 0, SRC_ELECTRONIC = 1, SRC_ESTIMATED = 2 };    /* GearSource */

void model_init(model_t *m, const model_params_t *p)
{
    memset(m, 0, sizeof *m);
    m->p = *p;
    if (m->p.wheel_m <= 0) m->p.wheel_m = 2.105f;
    m->habit = p->habit_rpm > 0 ? p->habit_rpm : 88;
    m->wbal_on = coach_params_valid(&p->coach);
    if (m->wbal_on) {
        coach_wbal_init(&m->wbal, &p->coach);
        if (p->tau_scale > 0) m->wbal.tau_scale = p->tau_scale;
    }
}

static float ratio_of(const model_params_t *p, uint8_t f, uint8_t r)
{
    if (!f || !r || f > p->n_front || r > p->n_rear || !p->cogs[r - 1]) return NAN;
    return (float)p->chainrings[f - 1] / p->cogs[r - 1];
}

bool model_gear(const model_params_t *p, float ratio, uint8_t *front, uint8_t *rear)
{
    float best = MODEL_RATIO_TOL;
    bool found = false;
    for (uint8_t f = 1; f <= p->n_front; f++)
        for (uint8_t r = 1; r <= p->n_rear; r++) {
            float e = fabsf(ratio / ratio_of(p, f, r) - 1);
            if (e < best) { best = e; *front = f; *rear = r; found = true; }
        }
    return found;
}

/* The gear after a shift in `dir`; false at the end of the range. Rear first, then the chainring. */
static bool next_gear(const model_params_t *p, uint8_t dir, uint8_t f, uint8_t r, uint8_t *nf, uint8_t *nr)
{
    *nf = f; *nr = r;
    if (!p->n_rear) return true;                       /* electronic without teeth: the end is not known */
    if (dir == DIR_EASIER) { if (r > 1) { *nr = r - 1; return true; } if (f > 1) { *nf = f - 1; return true; } }
    else { if (r < p->n_rear) { *nr = r + 1; return true; } if (f < p->n_front) { *nf = f + 1; return true; } }
    return false;
}

void model_step(model_t *m, const model_in_t *in, model_out_t *o)
{
    const model_params_t *p = &m->p;
    memset(o, 0, sizeof *o);
    uint16_t ftp = m->wbal_on ? p->coach.ftp_w : 0;

    /* W'bal and 3 s power */
    o->wbal_j = NAN;
    if (in->has_power) {
        m->pw[m->n_pw++ % 3] = in->power_w;
        if (m->wbal_on) o->wbal_j = (float)coach_wbal_step(&m->wbal, in->power_w);
    } else {
        m->n_pw = 0;
    }
    if (in->has_power && ftp) {
        int k = m->n_pw < 3 ? (int)m->n_pw : 3;
        float s = 0;
        for (int i = 0; i < k; i++) s += m->pw[i];
        float r = s / k / ftp;
        o->zone = r < 0.55f ? 1 : r < 0.75f ? 2 : r < 0.90f ? 3 : r < 1.05f ? 4 : r < 1.20f ? 5 : r < 1.50f ? 6 : 7;
    }

    /* target power for the grade ahead */
    o->target_lo_w = o->target_hi_w = NAN;
    float g = !isnan(in->grade_ahead_pct) ? in->grade_ahead_pct : !isnan(in->grade_pct) ? in->grade_pct : 0;
    if (p->base_w && g >= MODEL_DESCENT_PCT) {
        float t = p->base_w * (1 + MODEL_GRADE_ALPHA * g / 100);
        t = fminf(fmaxf(t, 0.6f * p->base_w), 1.2f * p->base_w);
        if (m->wbal_on && m->wbal.bal_j < 0.25 * m->wbal.wprime_j) t = fminf(t, p->coach.cp_w);
        o->target_lo_w = t * (1 - MODEL_TARGET_BAND);
        o->target_hi_w = t * (1 + MODEL_TARGET_BAND);
    }

    /* gear */
    uint8_t f = 0, r = 0;
    if (in->front && in->rear) { f = in->front; r = in->rear; o->source = SRC_ELECTRONIC; }
    else if (p->n_front && p->n_rear && in->has_speed && in->has_cadence && in->cadence_rpm >= MODEL_MIN_CAD &&
             model_gear(p, in->speed_mps / (in->cadence_rpm / 60 * p->wheel_m), &f, &r)) o->source = SRC_ESTIMATED;
    o->front = f; o->rear = r;
    bool shifted = f && m->last_front && (f != m->last_front || r != m->last_rear);
    if (f) { m->last_front = f; m->last_rear = r; }

    /* what the cadence asks for */
    bool silent = !in->has_cadence || !in->has_speed || in->speed_mps < MODEL_MIN_SPEED || in->cadence_rpm < MODEL_MIN_CAD ||
                  (!isnan(in->grade_pct) && in->grade_pct < MODEL_DESCENT_PCT) ||
                  (ftp && in->has_power && in->power_w > MODEL_SPRINT_FTP * ftp);
    float c = in->cadence_rpm, h = m->habit;
    uint8_t want = DIR_NONE;
    uint16_t tc = 0;
    if (!silent) {
        bool climb = !isnan(in->grade_ahead_pct) && !isnan(in->grade_pct) &&
                     in->grade_ahead_pct - in->grade_pct >= MODEL_CLIMB_AHEAD && c < h + MODEL_CAD_BAND / 2;
        uint8_t d = c < h - MODEL_CAD_BAND || climb ? DIR_EASIER : c > h + MODEL_CAD_BAND ? DIR_HARDER : DIR_NONE;
        uint8_t nf, nr;
        if (d && (!f || next_gear(p, d, f, r, &nf, &nr))) {
            float now_r = f ? ratio_of(p, f, r) : NAN, next_r = f ? ratio_of(p, nf, nr) : NAN;
            float after = now_r / next_r * c;
            if (isnan(after)) want = d;
            else if (climb || fabsf(after - h) < fabsf(c - h)) { want = d; tc = (uint16_t)(after + 0.5f); }
        }
        bool steady = !in->has_power || !ftp || (in->power_w >= 0.5f * ftp && in->power_w <= 1.05f * ftp);
        if (steady && (isnan(in->grade_pct) || fabsf(in->grade_pct) < 6)) m->habit += (c - m->habit) / MODEL_HABIT_S;
    }

    /* debounce */
    m->t++;
    switch (m->st) {
    case MODEL_IDLE:
        if (want) { m->st = MODEL_PENDING; m->want = want; m->t = 1; }
        break;
    case MODEL_PENDING:
        if (shifted) { m->st = MODEL_QUIET; m->t = 0; }
        else if (want != m->want) { m->st = want ? MODEL_PENDING : MODEL_IDLE; m->want = want; m->t = 1; }
        if (m->st == MODEL_PENDING && m->t >= MODEL_HOLD_S) { m->st = MODEL_SHOWING; m->dir = m->want; m->t = 0; }
        break;
    case MODEL_SHOWING:
        if (shifted || silent || (want != m->dir && m->t >= MODEL_SHOW_S)) { m->st = MODEL_QUIET; m->t = 0; m->dir = DIR_NONE; }
        break;
    case MODEL_QUIET:
        if (m->t >= MODEL_QUIET_S) { m->st = MODEL_IDLE; m->t = 0; }
        break;
    }
    if (m->st == MODEL_SHOWING) {
        o->dir = m->dir;
        o->target_cadence_rpm = want == m->dir ? tc : 0;
    }
    o->habit_rpm = m->habit;
}
