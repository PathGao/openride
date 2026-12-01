/* hal_leds, hal_als and hal_audio on SF32. The LED driver and the ambient light sensor are not chosen (BOM), and the
 * dev board has neither: both answer false and the light thread runs the engine without output. The speaker path
 * (audio DAC + class-D amplifier) needs the SDK's audio server, which this project does not enable yet, and the v0.2
 * board (PROTOTYPE U24): hal_audio_init answers false and the audio thread drops what it renders. */
#include "hal_als.h"
#include "hal_audio.h"
#include "hal_leds.h"

bool hal_leds_init(uint8_t channel_ma) { return false; }
void hal_leds_set(const uint8_t (*rgb)[3], int n) {}
void hal_leds_sleep(bool sleep) {}

bool hal_als_init(void) { return false; }
bool hal_als_read_lux(float *lux) { return false; }

bool hal_audio_init(uint32_t rate) { return false; }
size_t hal_audio_write(const int16_t *pcm, size_t n) { return n; }
void hal_audio_amp(bool on) {}
