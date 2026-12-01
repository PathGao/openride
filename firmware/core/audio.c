#include "audio.h"
#include <math.h>
#include <string.h>

/* ---- IMA ADPCM (the public IMA/DVI algorithm and its two tables) ---- */
static const int8_t idx_tab[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };
static const int16_t step_tab[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
    118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
    1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894,
    6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
    32767 };

static int16_t adpcm_step(adpcm_state_t *s, uint8_t code)
{
    int step = step_tab[s->index], diff = step >> 3, p = s->pred;
    if (code & 4) diff += step;
    if (code & 2) diff += step >> 1;
    if (code & 1) diff += step >> 2;
    p += code & 8 ? -diff : diff;
    s->pred = (int16_t)(p > 32767 ? 32767 : p < -32768 ? -32768 : p);
    int i = s->index + idx_tab[code & 15];
    s->index = (int8_t)(i < 0 ? 0 : i > 88 ? 88 : i);
    return s->pred;
}

static void block_head(const uint8_t *b, adpcm_state_t *s)
{
    s->pred = (int16_t)(b[0] | b[1] << 8);
    s->index = (int8_t)(b[2] > 88 ? 88 : b[2]);
}

size_t adpcm_decode_block(const uint8_t *b, size_t n, int16_t *out)
{
    if (n < 4) return 0;
    if (n > AUDIO_ADPCM_BLOCK) n = AUDIO_ADPCM_BLOCK;
    adpcm_state_t s;
    block_head(b, &s);
    size_t k = 0;
    out[k++] = s.pred;                              /* the header value is the first sample */
    for (size_t i = 4; i < n; i++) { out[k++] = adpcm_step(&s, b[i] & 15); out[k++] = adpcm_step(&s, b[i] >> 4); }
    return k;
}

size_t adpcm_encode(const int16_t *pcm, size_t n, uint8_t *out, size_t cap)
{
    adpcm_state_t s = { 0, 0 };
    size_t o = 0;
    for (size_t i = 0; i < n;) {
        size_t m = n - i - 1 > 504 ? 504 : n - i - 1;   /* samples after the header one */
        if (o + 4 + (m + 1) / 2 > cap) break;
        s.pred = pcm[i];
        out[o++] = (uint8_t)pcm[i]; out[o++] = (uint8_t)((uint16_t)pcm[i] >> 8); out[o++] = (uint8_t)s.index; out[o++] = 0;
        i++;
        for (size_t j = 0; j < m; j++, i++) {
            int diff = pcm[i] - s.pred, step = step_tab[s.index];
            uint8_t code = 0;
            if (diff < 0) { code = 8; diff = -diff; }
            if (diff >= step) { code |= 4; diff -= step; }
            step >>= 1;
            if (diff >= step) { code |= 2; diff -= step; }
            step >>= 1;
            if (diff >= step) code |= 1;
            adpcm_step(&s, code);
            if (j & 1) out[o++] |= (uint8_t)(code << 4); else out[o] = code;
        }
        if (m & 1) o++;
    }
    return o;
}

/* ---- prompts: tone, length, gap; repeated `n` times ---- */
typedef struct { uint16_t hz, on_ms, gap_ms; uint8_t n; bool ding; } tone_t;
static const tone_t tones[] = {
    [AUDIO_SHORT] = { 2000, 120, 0, 1, false },
    [AUDIO_DOUBLE] = { 2000, 100, 80, 2, false },
    [AUDIO_LONG] = { 1600, 600, 0, 1, false },
    [AUDIO_TRIPLE] = { 2400, 90, 70, 3, false },
    [AUDIO_BELL] = { 2600, 320, 40, 2, true },     /* two struck notes that ring out */
};

static uint32_t prompt_len(uint8_t p) { const tone_t *t = &tones[p]; return (uint32_t)t->n * (t->on_ms + t->gap_ms) * (AUDIO_RATE / 1000); }

static float prompt_sample(uint8_t p, uint32_t i)
{
    const tone_t *t = &tones[p];
    uint32_t per = (uint32_t)(t->on_ms + t->gap_ms) * (AUDIO_RATE / 1000), k = i % per, on = (uint32_t)t->on_ms * (AUDIO_RATE / 1000);
    if (k >= on) return 0;
    float x = (float)k / AUDIO_RATE, env;
    if (t->ding) env = expf(-x * 12);
    else {                                          /* 5 ms ramps: no clicks */
        float r = 0.005f * AUDIO_RATE;
        env = fminf(1, fminf((float)k / r, (float)(on - k) / r));
    }
    float s = sinf(6.2831853f * t->hz * x);
    if (t->ding) s = 0.7f * s + 0.3f * sinf(6.2831853f * t->hz * 2.76f * x);   /* bell overtone */
    return env * s;
}

/* ---- player ---- */
void audio_init(audio_t *a)
{
    memset(a, 0, sizeof *a);
    a->volume = 70; a->sound_on = true; a->voice_on = true;
}

void audio_settings(audio_t *a, uint8_t volume, bool sound_on, bool voice_on)
{
    a->volume = volume > 100 ? 100 : volume;
    a->sound_on = sound_on;
    a->voice_on = voice_on;
}

void audio_prompt(audio_t *a, audio_prompt_t p, bool always)
{
    if (p < AUDIO_SHORT || p > AUDIO_BELL) return;
    uint8_t vol = always && a->volume < 50 ? 50 : a->volume;
    if (!always && (!a->sound_on || !vol)) return;
    if (p == AUDIO_BELL) {                          /* the rider pressed a key: now, whatever plays */
        if (a->src == AUDIO_PLAY_NAV) a->nav_ready = false;
        a->src = AUDIO_PLAY_PROMPT; a->prompt = AUDIO_BELL; a->vol = vol; a->pos = 0; a->ended = false;
        return;
    }
    if (a->n_prompts == sizeof a->prompts) return;
    a->prompt_vol[a->n_prompts] = vol;
    a->prompts[a->n_prompts++] = (uint8_t)p;
}

static void start_clip(audio_t *a, audio_src_t src)
{
    a->src = src; a->pos = 0; a->nibble = 0; a->vol = a->volume; a->ended = false;
}

bool audio_clip(audio_t *a, uint8_t codec, uint8_t purpose, const uint8_t *data, uint32_t n)
{
    if (!a->voice_on || !a->volume || codec != 2 /* AUDIO_IMA_ADPCM */ || n > VOICE_MAX_BYTES) return false;
    bool nav = purpose == 0;                        /* VOICE_NAV */
    audio_clip_t *c = nav ? &a->nav : &a->plugin;
    if (!nav && (a->plugin_ready || a->src == AUDIO_PLAY_PLUGIN)) return false;
    c->codec = codec; c->n = n;
    memcpy(c->buf, data, n);
    if (nav) {
        a->nav_ready = true;
        if (a->src == AUDIO_PLAY_NAV || a->src == AUDIO_PLAY_PLUGIN) { a->nav_ready = false; start_clip(a, AUDIO_PLAY_NAV); }
    } else a->plugin_ready = true;
    return true;
}

static bool next(audio_t *a)
{
    if (a->n_prompts) {
        a->src = AUDIO_PLAY_PROMPT; a->prompt = a->prompts[0]; a->vol = a->prompt_vol[0]; a->pos = 0;
        memmove(a->prompts, a->prompts + 1, --a->n_prompts);
        memmove(a->prompt_vol, a->prompt_vol + 1, a->n_prompts);
    } else if (a->nav_ready) { a->nav_ready = false; start_clip(a, AUDIO_PLAY_NAV); }
    else if (a->plugin_ready) { a->plugin_ready = false; start_clip(a, AUDIO_PLAY_PLUGIN); }
    else { a->src = AUDIO_IDLE; return false; }
    a->ended = false;
    return true;
}

/* One clip sample; false at the end of the clip. */
static bool clip_sample(audio_t *a, const audio_clip_t *c, int16_t *s)
{
    for (;;) {
        if (a->pos + 4 > c->n) return false;
        uint32_t len = c->n - a->pos < AUDIO_ADPCM_BLOCK ? c->n - a->pos : AUDIO_ADPCM_BLOCK;
        const uint8_t *b = c->buf + a->pos;
        if (a->nibble == 0) { block_head(b, &a->st); a->nibble = 1; *s = a->st.pred; return true; }
        uint32_t k = a->nibble - 1u;
        if (k < 2 * (len - 4)) {
            *s = adpcm_step(&a->st, (uint8_t)(k & 1 ? b[4 + k / 2] >> 4 : b[4 + k / 2] & 15));
            a->nibble++;
            return true;
        }
        a->pos += len;
        a->nibble = 0;
    }
}

size_t audio_render(audio_t *a, int16_t *out, size_t n, uint32_t now)
{
    size_t k = 0;
    while (k < n) {
        if (a->src == AUDIO_IDLE && !next(a)) break;
        float g = (float)a->vol / 100;
        if (a->src == AUDIO_PLAY_PROMPT) {
            if (a->pos >= prompt_len(a->prompt)) { a->src = AUDIO_IDLE; continue; }
            out[k++] = (int16_t)(prompt_sample(a->prompt, a->pos++) * g * 16000);
        } else {
            int16_t s;
            if (!clip_sample(a, a->src == AUDIO_PLAY_NAV ? &a->nav : &a->plugin, &s)) { a->src = AUDIO_IDLE; continue; }
            out[k++] = (int16_t)(s * g);
        }
    }
    if (k) a->ever = true;
    if (k < n && a->ever && !a->ended) { a->ended = true; a->quiet_ms = now; }
    return k;
}

bool audio_playing(const audio_t *a) { return a->src != AUDIO_IDLE || a->n_prompts || a->nav_ready || a->plugin_ready; }

audio_view_t audio_view(const audio_t *a) { return (audio_view_t){ a->ever, a->src != AUDIO_IDLE || !a->ended, a->quiet_ms }; }

bool audio_baro_ok(audio_view_t v, uint32_t t) { return !v.ever || (!v.sounding && t - v.quiet_ms >= AUDIO_BARO_TAIL_MS); }
