/* Speaker player (FIRMWARE §3.2 audio thread, PROTOCOL §13.13, ui.md §11): fixed prompts, navigation and plugin
 * voice clips, one at a time, rendered as 16 kHz mono PCM for the DAC. Pure logic; the audio thread feeds
 * audio_render's output to hal_audio and switches the amplifier off when it returns 0.
 * Ordering: a prompt playing is never cut (they are under 1 s), a voice clip waits for it; a new navigation clip
 * replaces the one playing or waiting and cuts a plugin clip; a plugin clip waits behind navigation; the bell
 * (a key the rider pressed) cuts whatever plays.
 * Clip codecs: IMA ADPCM only. Opus (the protocol's first choice) needs a decoder that is not in the firmware yet,
 * so DeviceHello.audio_codecs must list AUDIO_IMA_ADPCM alone until it is (PROTOCOL T14). */
#ifndef OPENRIDE_AUDIO_H
#define OPENRIDE_AUDIO_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "voice.h"

#define AUDIO_RATE 16000
#define AUDIO_BARO_TAIL_MS 200       /* FIRMWARE §7: baro readings are invalid while sounding and this long after */
#define AUDIO_ADPCM_BLOCK 256        /* PROTOCOL §13.13: 4-byte header + 252 bytes = 505 samples */

/* Fixed prompts. 1..3 are SoundPattern (Alert.sound); the generated tones stand in for the recorded clips of the
 * 提示音 partition (FIRMWARE §10.1) until that partition and its loader exist. */
typedef enum { AUDIO_SHORT = 1, AUDIO_DOUBLE = 2, AUDIO_LONG = 3, AUDIO_TRIPLE = 4, AUDIO_BELL = 5 } audio_prompt_t;

typedef enum { AUDIO_IDLE, AUDIO_PLAY_PROMPT, AUDIO_PLAY_NAV, AUDIO_PLAY_PLUGIN } audio_src_t;

typedef struct { uint8_t codec; uint32_t n; uint8_t buf[VOICE_MAX_BYTES]; } audio_clip_t;
typedef struct { int16_t pred; int8_t index; } adpcm_state_t;

typedef struct {
    uint8_t volume;                  /* Settings.volume_percent */
    bool sound_on, voice_on;         /* Settings.sound, Settings.voice_prompts */
    uint8_t prompts[4], n_prompts;
    uint8_t prompt_vol[4];
    bool nav_ready, plugin_ready;
    audio_clip_t nav, plugin;
    /* playing */
    audio_src_t src;
    uint8_t prompt, vol;
    uint32_t pos;                    /* samples into a prompt; bytes into a clip */
    adpcm_state_t st;
    uint16_t nibble;                 /* sample 0..504 within the current ADPCM block */
    bool ever, ended;
    uint32_t quiet_ms;               /* when sound last stopped */
} audio_t;

void audio_init(audio_t *a);
void audio_settings(audio_t *a, uint8_t volume, bool sound_on, bool voice_on);
/* always: off-route and low battery play even with sound off, at no less than 50 % (ui.md §11 proposal). */
void audio_prompt(audio_t *a, audio_prompt_t p, bool always);
/* A received clip (voice_rx_t DONE). false when it is not played: voice off, volume 0, unknown codec, plugin busy. */
bool audio_clip(audio_t *a, uint8_t codec, uint8_t purpose, const uint8_t *data, uint32_t n);
/* Up to n samples into out; fewer (0) when nothing is left to play. now_ms stamps the end of sound for the baro. */
size_t audio_render(audio_t *a, int16_t *out, size_t n, uint32_t now_ms);
bool audio_playing(const audio_t *a);
/* What the barometer needs to know, published by the audio thread as a snapshot. */
typedef struct { bool ever, sounding; uint32_t quiet_ms; } audio_view_t;
audio_view_t audio_view(const audio_t *a);
/* Whether a barometer reading taken at t_ms is valid (FIRMWARE §7). */
bool audio_baro_ok(audio_view_t v, uint32_t t_ms);

/* IMA ADPCM in the §13.13 block layout. The encoder is for tests and the simulator's fake phone. */
size_t adpcm_decode_block(const uint8_t *blk, size_t n, int16_t *out);   /* returns samples */
size_t adpcm_encode(const int16_t *pcm, size_t n, uint8_t *out, size_t cap);   /* returns bytes */

#endif
