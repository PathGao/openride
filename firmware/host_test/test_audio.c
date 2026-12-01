/* Speaker player: IMA ADPCM block layout of PROTOCOL §13.13, the queue and replacement rules, settings, and the
 * barometer window of FIRMWARE §7. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "audio.h"

static audio_t a;
static int16_t pcm[AUDIO_RATE * 2];
static uint8_t enc[VOICE_MAX_BYTES];

static size_t tone_clip(float hz, size_t n)
{
    for (size_t i = 0; i < n; i++) pcm[i] = (int16_t)(8000 * sinf(6.2831853f * hz * (float)i / AUDIO_RATE));
    return adpcm_encode(pcm, n, enc, sizeof enc);
}

static void adpcm_round_trip(void)
{
    size_t n = 505 * 3 + 100, bytes = tone_clip(440, n);
    CHECK_EQ(bytes, 3 * 256 + 4 + 50);                      /* full blocks of 505 samples, then 100 */
    int16_t out[505];
    double err = 0;
    size_t k = 0;
    for (size_t o = 0; o < bytes; o += 256) {
        size_t m = adpcm_decode_block(enc + o, bytes - o < 256 ? bytes - o : 256, out);
        CHECK(m == 505 || (o == 768 && m == 101));          /* the last block has one padding nibble */
        for (size_t i = 0; i < m && k < n; i++, k++) err += abs(out[i] - pcm[k]);
    }
    CHECK_EQ(k, n);
    CHECK(err / (double)n < 200);                           /* 8000-amplitude tone, 4-bit codec */
    CHECK_EQ(out[0], pcm[505 * 3]);                         /* the block header is the first sample, exact */
}

/* Render everything and say which source played when. */
static int order[16], n_order;
static uint32_t now;
static void drain(uint32_t max_ms)
{
    int16_t buf[160];
    for (uint32_t t = 0; t < max_ms; t += 10, now += 10) {
        audio_src_t before = a.src;
        size_t got = audio_render(&a, buf, 160, now);
        if (got && (n_order == 0 || order[n_order - 1] != (int)a.src) && a.src != AUDIO_IDLE) order[n_order++] = a.src;
        (void)before;
        if (!got) break;
    }
}

static void prompts_then_voice(void)
{
    audio_init(&a);
    n_order = 0;
    audio_prompt(&a, AUDIO_DOUBLE, false);
    int16_t buf[160];
    audio_render(&a, buf, 160, now);                        /* the prompt has started */
    size_t b = tone_clip(300, 8000);
    CHECK(audio_clip(&a, 2, 0, enc, (uint32_t)b));          /* nav waits for the prompt */
    CHECK_EQ(a.src, AUDIO_PLAY_PROMPT);
    drain(3000);
    CHECK_EQ(n_order, 2);
    CHECK_EQ(order[0], AUDIO_PLAY_PROMPT);
    CHECK_EQ(order[1], AUDIO_PLAY_NAV);
    CHECK(!audio_playing(&a));
}

static void nav_replaces(void)
{
    audio_init(&a);
    int16_t buf[160];
    size_t b = tone_clip(300, 16000);
    audio_clip(&a, 2, 0, enc, (uint32_t)b);
    for (int i = 0; i < 20; i++) audio_render(&a, buf, 160, now);
    uint32_t pos = a.pos;
    CHECK(pos > 0);
    audio_clip(&a, 2, 0, enc, (uint32_t)b);                 /* newer nav: starts over at once */
    CHECK_EQ(a.pos, 0);
    CHECK_EQ(a.src, AUDIO_PLAY_NAV);
    /* plugin waits behind nav; nav cuts a plugin clip */
    CHECK(audio_clip(&a, 2, 1, enc, (uint32_t)b));
    CHECK_EQ(a.src, AUDIO_PLAY_NAV);
    CHECK(!audio_clip(&a, 2, 1, enc, (uint32_t)b));         /* one plugin clip waits at a time */
    audio_init(&a);
    audio_clip(&a, 2, 1, enc, (uint32_t)b);
    audio_render(&a, buf, 160, now);
    CHECK_EQ(a.src, AUDIO_PLAY_PLUGIN);
    audio_clip(&a, 2, 0, enc, (uint32_t)b);
    CHECK_EQ(a.src, AUDIO_PLAY_NAV);
    /* the bell cuts navigation */
    audio_prompt(&a, AUDIO_BELL, false);
    CHECK_EQ(a.src, AUDIO_PLAY_PROMPT);
    n_order = 0;
    drain(3000);
    CHECK_EQ(n_order, 1);
}

static void settings_gate(void)
{
    audio_init(&a);
    size_t b = tone_clip(300, 1000);
    audio_settings(&a, 70, true, false);
    CHECK(!audio_clip(&a, 2, 0, enc, (uint32_t)b));         /* voice prompts off: received and dropped */
    audio_settings(&a, 0, true, true);
    CHECK(!audio_clip(&a, 2, 0, enc, (uint32_t)b));         /* volume 0 */
    audio_settings(&a, 70, true, true);
    CHECK(!audio_clip(&a, 1, 0, enc, (uint32_t)b));         /* Opus: no decoder yet */
    audio_settings(&a, 70, false, true);
    audio_prompt(&a, AUDIO_SHORT, false);
    CHECK(!audio_playing(&a));                              /* sound off */
    audio_prompt(&a, AUDIO_TRIPLE, true);                   /* off route plays anyway */
    CHECK(audio_playing(&a));
    audio_settings(&a, 10, false, true);
    audio_init(&a);
    audio_settings(&a, 10, true, true);
    audio_prompt(&a, AUDIO_TRIPLE, true);
    CHECK_EQ(a.prompt_vol[0], 50);
}

static void baro_window(void)
{
    audio_init(&a);
    now = 1000;
    CHECK(audio_baro_ok(audio_view(&a), now));
    audio_prompt(&a, AUDIO_SHORT, false);
    CHECK(audio_playing(&a));
    int16_t buf[160];
    audio_render(&a, buf, 160, now);
    CHECK(!audio_baro_ok(audio_view(&a), now));
    while (audio_render(&a, buf, 160, now) == 160) now += 10;
    uint32_t end = now;
    CHECK(!audio_baro_ok(audio_view(&a), end + 199));
    CHECK(audio_baro_ok(audio_view(&a), end + 200));
    audio_prompt(&a, AUDIO_SHORT, false);                   /* a new sound closes the window again */
    audio_render(&a, buf, 160, end + 300);
    CHECK(!audio_baro_ok(audio_view(&a), end + 300));
}

int main(void)
{
    RUN(adpcm_round_trip); RUN(prompts_then_voice); RUN(nav_replaces); RUN(settings_gate); RUN(baro_window);
    return DONE();
}
