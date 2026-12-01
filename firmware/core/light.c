#include "light.h"
#include <math.h>
#include <string.h>

/* ---- one animation: parameters, keyframes, rendering (design/light.md §8.3) ---- */
static int32_t R(light_v_t v, const light_params_t *p) { return v.p >= 0 ? p->v[v.p] : v.k; }

static uint32_t period_of(const light_anim_t *a, const light_params_t *p)
{
    int32_t t = R(a->period, p);
    return t > 0 ? (uint32_t)t : 1;
}

uint32_t light_total_ms(const light_anim_t *a, const light_params_t *p)
{
    int32_t rep = R(a->repeat, p);
    return a->loop ? UINT32_MAX : period_of(a, p) * (uint32_t)(rep > 0 ? rep : 1);
}

static void slice(const light_track_t *t, const light_params_t *p, int *g0, int *g1)
{
    *g0 = R(t->s0, p);
    *g1 = R(t->s1, p);
    if (*g0 < 0) *g0 = 0;
    if (*g1 > t->n_groups) *g1 = t->n_groups;
}

uint8_t light_zones(const light_anim_t *a, const light_params_t *p)
{
    uint8_t z = 0;
    for (int k = 0; k < a->n_tracks; k++) {
        int g0, g1;
        slice(&a->tracks[k], p, &g0, &g1);
        for (int g = g0; g < g1; g++)
            for (int i = 0; i < LIGHT_NL; i++)
                if (a->tracks[k].groups[g] >> i & 1) z |= 1u << light_def.zone_of[i];
    }
    return z;
}

typedef struct { bool hue; float h, r, g, b; } col_t;

static void hsv(float h, float *rgb)
{
    h = fmodf(h, 360);
    if (h < 0) h += 360;
    for (int c = 0; c < 3; c++) {
        static const float n[3] = { 5, 3, 1 };
        float k = fmodf(n[c] + h / 60, 6), m = fminf(fminf(k, 4 - k), 1);
        rgb[c] = 255 * (1 - fmaxf(0, m));
    }
}

static col_t color(int32_t code, bool night)
{
    col_t c = { 0 };
    uint32_t rgb = (uint32_t)code & 0xFFFFFF;
    if ((code & 0x3000000) == 0x2000000) { c.hue = true; c.h = (float)(code & 0xFFFF); hsv(c.h, &c.r); return c; }
    if ((code & 0x3000000) == 0x1000000 && (code & 0xFF) < LIGHT_NC)
        rgb = (night ? light_def.night_palette : light_def.palette)[code & 0xFF];
    c.r = (float)(rgb >> 16); c.g = (float)(rgb >> 8 & 0xFF); c.b = (float)(rgb & 0xFF);
    return c;
}

static float ease(uint8_t e, float t)
{
    switch (e) {
    case LIGHT_EASE_IN: return t * t;
    case LIGHT_EASE_OUT: return 1 - (1 - t) * (1 - t);
    case LIGHT_EASE_INOUT: return 0.5f - 0.5f * cosf(3.14159265f * t);
    case LIGHT_EASE_STEP: return t < 1 ? 0 : 1;
    default: return t;
    }
}

static int32_t key_t_ms(const light_key_t *k, const light_params_t *p, uint32_t period)
{
    (void)p;
    return k->pct ? (int32_t)((int64_t)k->t * (int32_t)period / 1000) : k->t;
}

static light_px_t sample(const light_track_t *tr, const light_params_t *p, bool night, uint32_t period, float t)
{
    const light_key_t *K = tr->keys;
    light_px_t o;
    int n = tr->n_keys, i = 0;
    while (i < n && t > (float)key_t_ms(&K[i], p, period)) i++;
    if (i == 0 || i == n) {                        /* before the first key or after the last: hold it */
        const light_key_t *k = &K[i == 0 ? 0 : n - 1];
        col_t c = color(R(k->col, p), night);
        o.r = c.r; o.g = c.g; o.b = c.b; o.v = (float)R(k->v, p) / 1000;
        return o;
    }
    const light_key_t *a = &K[i - 1], *b = &K[i];
    float ta = (float)key_t_ms(a, p, period), tb = (float)key_t_ms(b, p, period);
    float f = ease(b->ease, (t - ta) / (tb - ta > 0 ? tb - ta : 1));
    col_t x = color(R(a->col, p), night), y = color(R(b->col, p), night);
    if (x.hue && y.hue) { float rgb[3]; hsv(x.h + (y.h - x.h) * f, rgb); o.r = rgb[0]; o.g = rgb[1]; o.b = rgb[2]; }
    else { o.r = x.r + (y.r - x.r) * f; o.g = x.g + (y.g - x.g) * f; o.b = x.b + (y.b - x.b) * f; }
    float va = (float)R(a->v, p) / 1000, vb = (float)R(b->v, p) / 1000;
    o.v = va + (vb - va) * f;
    return o;
}

void light_render(const light_anim_t *a, const light_params_t *p, bool night, uint32_t t, light_px_t f[LIGHT_NL],
                  uint16_t only)
{
    uint32_t period = period_of(a, p);
    bool wrap = a->loop || R(a->repeat, p) > 1;
    for (int k = 0; k < a->n_tracks; k++) {
        const light_track_t *tr = &a->tracks[k];
        int g0, g1;
        slice(tr, p, &g0, &g1);
        for (int g = g0; g < g1; g++) {
            uint16_t m = tr->groups[g] & only;
            if (!m) continue;
            /* stagger counts from the first group of the slice, as the json's slice takes groups off the list */
            int64_t local = (int64_t)t - tr->delay - (int64_t)(g - g0) * tr->stagger;
            if (wrap) { local %= (int64_t)period; if (local < 0) local += period; }
            light_px_t s = sample(tr, p, night, period, (float)local);
            for (int i = 0; i < LIGHT_NL; i++)
                if (m >> i & 1 && s.v > f[i].v) f[i] = s;
        }
    }
}

/* ---- arbitration (§4) ---- */
light_params_t light_params(int anim, const char *preset)
{
    const light_anim_t *a = &light_anims[anim];
    light_params_t p;
    memcpy(p.v, a->defaults, sizeof p.v);
    for (int i = 0; preset && i < a->n_presets; i++)
        if (!strcmp(a->presets[i].name, preset))
            for (int k = 0; k < LIGHT_NP; k++)
                if (a->presets[i].mask >> k & 1) p.v[k] = a->presets[i].v[k];
    return p;
}

void light_init(light_t *l)
{
    memset(l, 0, sizeof *l);
    for (int i = 0; i < LIGHT_MAX_ITEMS; i++) l->it[i].anim = -1;
}

static const light_anim_t *A(const light_item_t *it) { return &light_anims[it->anim]; }
static uint8_t prio(const light_item_t *it) { return light_def.layer_prio[A(it)->layer]; }
static bool is_base(const light_item_t *it) { return prio(it) < light_def.layer_prio[LIGHT_L_PLUGIN]; }

static light_item_t *find(light_t *l, int anim)
{
    for (int i = 0; i < LIGHT_MAX_ITEMS; i++) if (l->it[i].anim == anim) return &l->it[i];
    return NULL;
}

void light_trigger(light_t *l, int anim, const light_params_t *p)
{
    const light_anim_t *a = &light_anims[anim];
    light_params_t d = p ? *p : light_params(anim, NULL);
    light_item_t *ex = find(l, anim);
    if (a->loop) {
        if (ex) { ex->p = d; return; }
        if (light_def.layer_single_loop[a->layer])
            for (int i = 0; i < LIGHT_MAX_ITEMS; i++)
                if (l->it[i].anim >= 0 && A(&l->it[i])->layer == a->layer && A(&l->it[i])->loop) l->it[i].anim = -1;
    } else if (ex) ex->anim = -1;
    light_item_t *slot = find(l, -1);
    if (!slot) return;             /* 12 at once only with a stuck caller: the new one is dropped */
    *slot = (light_item_t){ .anim = (int16_t)anim, .p = d, .state = LIGHT_WAIT, .seq = l->seq++ };
}

void light_stop(light_t *l, int anim)
{
    light_item_t *it = find(l, anim);
    if (it) it->anim = -1;
}

bool light_active(const light_t *l, int anim) { return find((light_t *)l, anim) != NULL; }
void light_set_night(light_t *l, bool night) { l->night = night; }
int light_top(const light_t *l) { return l->n_last_run ? l->last_run[0] : -1; }

static bool before(const light_item_t *x, const light_item_t *y)   /* (prio, rank, started, first come) */
{
    if (prio(x) != prio(y)) return prio(x) > prio(y);
    if (A(x)->rank != A(y)->rank) return A(x)->rank > A(y)->rank;
    if (x->started != y->started) return x->started;
    return x->seq < y->seq;
}

static uint16_t zone_leds(uint8_t zones)
{
    uint16_t m = 0;
    for (int i = 0; i < LIGHT_NL; i++) if (zones >> light_def.zone_of[i] & 1) m |= 1u << i;
    return m;
}

static uint32_t mix(uint32_t h, uint32_t x) { return (h ^ x) * 16777619u; }
static uint32_t item_sig(uint32_t h, const light_item_t *it)
{
    if (!it) return mix(h, 0xFFFF);
    h = mix(h, (uint32_t)it->anim);
    for (int k = 0; k < LIGHT_NP; k++) h = mix(h, (uint32_t)it->p.v[k]);
    return h;
}

bool light_step(light_t *l, uint32_t dt, light_px_t out[LIGHT_NL])
{
    l->now_ms += dt;
    light_item_t *focus[LIGHT_MAX_ITEMS], *running[LIGHT_MAX_ITEMS], *data = NULL, *ambi = NULL;
    int nf = 0, nr = 0;
    for (int i = 0; i < LIGHT_MAX_ITEMS; i++) {
        light_item_t *it = &l->it[i];
        if (it->anim < 0) continue;
        if (is_base(it)) {
            it->state = LIGHT_BASE;
            if (A(it)->layer == LIGHT_L_DATA && !data) data = it;
            if (A(it)->layer == LIGHT_L_AMBIENT && !ambi) ambi = it;
            continue;
        }
        int j = nf++;
        while (j > 0 && before(it, focus[j - 1])) { focus[j] = focus[j - 1]; j--; }
        focus[j] = it;
    }
    /* Each animation claims all its zones or none (rule 2); the ones that lose follow their preempt (rule 3). */
    uint8_t claimed = 0;
    for (int i = 0; i < nf; i++) {
        light_item_t *it = focus[i];
        uint8_t z = light_zones(A(it), &it->p);
        if (!(z & claimed)) { it->started = true; it->state = LIGHT_RUN; running[nr++] = it; claimed |= z; continue; }
        if (!it->started) { it->state = LIGHT_WAIT; continue; }
        switch (A(it)->preempt) {
        case LIGHT_PRE_DROP: it->anim = -1; break;
        case LIGHT_PRE_RESTART: it->local_ms = 0; it->state = LIGHT_SUSP; break;
        case LIGHT_PRE_FOLLOW: it->state = LIGHT_SUSP_FOLLOW; break;
        default: it->state = LIGHT_SUSP; break;      /* resume, defer */
        }
    }
    int16_t next[LIGHT_MAX_ITEMS * 2];
    light_params_t next_p[LIGHT_MAX_ITEMS * 2];
    int nn = 0;
    for (int i = 0; i < LIGHT_MAX_ITEMS; i++) {
        light_item_t *it = &l->it[i];
        if (it->anim < 0) continue;
        if (it->state == LIGHT_BASE || it->state == LIGHT_RUN || it->state == LIGHT_SUSP_FOLLOW) it->local_ms += dt;
        if (it->state == LIGHT_WAIT && !A(it)->loop && (it->wait_ms += dt) > A(it)->ttl) { it->anim = -1; continue; }
        if (it->local_ms >= light_total_ms(A(it), &it->p)) {
            const light_anim_t *a = A(it);
            if (a->next >= 0) {           /* the follower gets its defaults overlaid with the parameters this one declares */
                next_p[nn] = light_params(a->next, NULL);
                for (int k = 0; k < LIGHT_NP; k++) if (a->has >> k & 1) next_p[nn].v[k] = it->p.v[k];
                next[nn++] = a->next;
            }
            if (a->next_ambient >= 0) { next_p[nn] = light_params(a->next_ambient, NULL); next[nn++] = a->next_ambient; }
            it->anim = -1;
        }
    }
    for (int i = 0; i < nr; i++) if (running[i]->anim < 0) { memmove(&running[i], &running[i + 1], (size_t)(nr - i - 1) * sizeof *running); nr--; i--; }
    if (data && data->anim < 0) data = NULL;
    if (ambi && ambi->anim < 0) ambi = NULL;

    /* Data and ambient go where no animation claimed; ambient also not where data is (rule 6). */
    light_px_t target[LIGHT_NL] = { 0 }, base[LIGHT_NL] = { 0 };
    uint16_t free_leds = (uint16_t)~zone_leds(claimed);
    if (data) light_render(A(data), &data->p, l->night, data->local_ms, base, free_leds);
    if (ambi) light_render(A(ambi), &ambi->p, l->night, ambi->local_ms, base,
                           free_leds & (uint16_t)~(data ? zone_leds(light_zones(A(data), &data->p)) : 0));
    float dim = nr ? light_def.focus_dim : 1;
    for (int i = 0; i < LIGHT_NL; i++) { target[i] = base[i]; target[i].v *= dim; }
    for (int i = 0; i < nr; i++) light_render(A(running[i]), &running[i]->p, l->night, running[i]->local_ms, target, 0xFFF);

    /* Crossfade when a main animation leaves or the base changes, never when one only starts (rule 7). */
    uint32_t sig = 2166136261u;
    for (int i = 0; i < nr; i++) sig = mix(sig, (uint32_t)running[i]->anim);
    sig = item_sig(item_sig(sig, data), ambi);
    if (sig != l->last_sig) {
        bool same_run = nr == l->n_last_run, only_added = nr > l->n_last_run;
        for (int i = 0; i < l->n_last_run; i++) {
            bool in = false;
            for (int j = 0; j < nr; j++) in |= running[j]->anim == l->last_run[i];
            only_added &= in;
            same_run &= i < nr && running[i]->anim == l->last_run[i];
        }
        if (!only_added) {
            memcpy(l->snap, l->shown, sizeof l->snap);
            l->fading = true;
            l->fade_start = l->now_ms;
            l->fade_ms = same_run ? light_def.data_crossfade_ms : light_def.crossfade_ms;
        } else l->fading = false;
        l->last_sig = sig;
        l->n_last_run = (uint8_t)nr;
        for (int i = 0; i < nr; i++) l->last_run[i] = running[i]->anim;
    }
    float k = 1;
    if (l->fading) { k = (float)(l->now_ms - l->fade_start) / (float)l->fade_ms; if (k >= 1) { k = 1; l->fading = false; } }
    bool lit = false;
    for (int i = 0; i < LIGHT_NL; i++) {
        light_px_t s = target[i];
        if (k < 1) {
            light_px_t a = l->snap[i];
            float v = a.v + (s.v - a.v) * k;
            float r = a.r * a.v + (s.r * s.v - a.r * a.v) * k, g = a.g * a.v + (s.g * s.v - a.g * a.v) * k,
                  b = a.b * a.v + (s.b * s.v - a.b * a.v) * k;
            if (v > 1e-4f) { s.r = r / v; s.g = g / v; s.b = b / v; }
            s.v = v;
        }
        l->shown[i] = s;
        lit |= s.v > 1e-3f;
    }
    if (out) memcpy(out, l->shown, sizeof l->shown);
    for (int i = 0; i < nn; i++) light_trigger(l, next[i], &next_p[i]);
    bool any = false;
    for (int i = 0; i < LIGHT_MAX_ITEMS; i++) any |= l->it[i].anim >= 0;
    return any || lit || l->fading;
}

/* ---- output (§1, §6) ---- */
static void to_phys(const light_px_t f[LIGHT_NL], const light_layout_t *L, light_px_t *o)
{
    for (int j = 0; j < L->n; j++) {
        float v = 0, r = 0, g = 0, b = 0;
        int n = 0, first = -1;
        for (int i = 0; i < LIGHT_NL; i++) {
            if (!(L->map[j] >> i & 1)) continue;
            if (first < 0) first = i;
            n++;
            v += f[i].v; r += f[i].r * f[i].v; g += f[i].g * f[i].v; b += f[i].b * f[i].v;
        }
        o[j].v = v / (float)n;
        if (v > 1e-6f) { o[j].r = r / v; o[j].g = g / v; o[j].b = b / v; }
        else { o[j].r = f[first].r; o[j].g = f[first].g; o[j].b = f[first].b; }
    }
}

void light_phys(const light_px_t f[LIGHT_NL], int layout, light_px_t out[LIGHT_MAX_PHYS]) { to_phys(f, &light_def.layouts[layout], out); }

void light_output(const light_px_t f[LIGHT_NL], int layout, float ambient, bool night, uint8_t rgb[][3])
{
    const light_layout_t *L = &light_def.layouts[layout];
    light_px_t ph[LIGHT_MAX_PHYS];
    to_phys(f, L, ph);
    float amb = fminf(fmaxf(ambient, light_def.ambient_min), light_def.ambient_max);
    float scale = amb * (night ? light_def.night_scale : 1);
    for (int j = 0; j < L->n; j++) {
        float lvl = powf(fminf(1, ph[j].v * scale), light_def.gamma);
        float c[3] = { ph[j].r, ph[j].g, ph[j].b };
        for (int k = 0; k < 3; k++) rgb[j][k] = (uint8_t)(c[k] * lvl + 0.5f);
    }
}

/* ---- safety checks (§9) ---- */
static int hue_class(const light_px_t *s)   /* 0 other, 1 red, 2 blue */
{
    float r = s->r, g = s->g, b = s->b, mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b));
    if (mx <= 0 || (mx - mn) / mx < 0.5f) return 0;
    float h = mx == r ? 60 * fmodf((g - b) / (mx - mn), 6) : mx == g ? 60 * ((b - r) / (mx - mn) + 2) : 60 * ((r - g) / (mx - mn) + 4);
    h = fmodf(h, 360);
    if (h < 0) h += 360;
    return h < 25 || h > 335 ? 1 : h >= 200 && h <= 260 ? 2 : 0;
}

static unsigned check_one(const light_anim_t *a, const light_params_t *p, const light_layout_t *L, float *max_v)
{
    enum { MAXF = 8 };
    unsigned bad = 0;
    uint32_t period = period_of(a, p), dur = a->loop ? (2 * period > 3000 ? 2 * period : 3000) : light_total_ms(a, p);
    bool armed[LIGHT_MAX_PHYS];
    uint32_t ts[LIGHT_MAX_PHYS][MAXF];
    int nts[LIGHT_MAX_PHYS] = { 0 };
    int last_k = -1;
    uint32_t last_t = 0;
    int nflash = light_def.max_flashes_per_s < MAXF ? light_def.max_flashes_per_s : MAXF - 1;
    for (int j = 0; j < L->n; j++) armed[j] = true;
    for (uint32_t t = 0; t <= dur; t += 5) {
        light_px_t f[LIGHT_NL] = { 0 }, ph[LIGHT_MAX_PHYS];
        light_render(a, p, false, t, f, 0xFFF);
        for (int i = 0; i < LIGHT_NL; i++) if (f[i].v > *max_v) *max_v = f[i].v;
        to_phys(f, L, ph);
        for (int j = 0; j < L->n; j++) {
            if (armed[j] && ph[j].v >= light_def.flash_on) {
                armed[j] = false;
                /* the (n+1)th flash within 1 s of the 1st of the last n+1 */
                memmove(&ts[j][1], &ts[j][0], (MAXF - 1) * sizeof ts[j][0]);
                ts[j][0] = t;
                if (nts[j] < MAXF) nts[j]++;
                if (nts[j] > nflash && t - ts[j][nflash] < 1000) bad |= LIGHT_BAD_FLASH;
                int k = hue_class(&ph[j]);
                if (last_k >= 0 && t - last_t < light_def.no_red_blue_ms && k && last_k && k != last_k) bad |= LIGHT_BAD_RED_BLUE;
                last_k = k;
                last_t = t;
            } else if (ph[j].v <= light_def.flash_rearm) armed[j] = true;
        }
    }
    return bad;
}

unsigned light_validate(const light_anim_t *a, bool plugin)
{
    unsigned bad = 0;
    int idx = (int)(a - light_anims), n = a->n_presets ? a->n_presets : 1;
    for (int l = 0; l < LIGHT_NLAYOUT; l++)
        for (int k = 0; k < n; k++) {
            light_params_t p;
            if (idx >= 0 && idx < LIGHT_N_ALL) p = light_params(idx, a->n_presets ? a->presets[k].name : NULL);
            else memcpy(p.v, a->defaults, sizeof p.v);   /* a plugin's animation, not from the table */
            float max_v = 0;
            bad |= check_one(a, &p, &light_def.layouts[l], &max_v);
            if (!plugin) continue;
            if (light_zones(a, &p) & ~light_def.plugin_zones) bad |= LIGHT_BAD_ZONE;
            if (!a->loop && light_total_ms(a, &p) > light_def.plugin_max_once_ms) bad |= LIGHT_BAD_LONG;
            if (a->loop && period_of(a, &p) < light_def.plugin_min_loop_ms) bad |= LIGHT_BAD_FAST_LOOP;
            if (max_v > light_def.plugin_max_v + 1e-6f) bad |= LIGHT_BAD_BRIGHT;
        }
    if (plugin) {
        int keys = 0;
        for (int t = 0; t < a->n_tracks; t++) keys += a->tracks[t].n_keys;
        if (a->n_tracks > light_def.plugin_max_tracks || keys > light_def.plugin_max_keys) bad |= LIGHT_BAD_SIZE;
        if (a->layer != LIGHT_L_PLUGIN) bad |= LIGHT_BAD_LAYER;
    }
    return bad;
}
