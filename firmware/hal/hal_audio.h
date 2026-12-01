/* Speaker, FIRMWARE §4 hal_audio: SF32 audio DAC (DACP/DACN differential) into a class-D amplifier whose enable is on
 * TCA9535 P06 (PROTOTYPE 3.2). 16 kHz mono 16-bit. The simulator plays through the PC's sound card. */
#ifndef OPENRIDE_HAL_AUDIO_H
#define OPENRIDE_HAL_AUDIO_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool hal_audio_init(uint32_t rate);
size_t hal_audio_write(const int16_t *pcm, size_t n);    /* blocks until queued; returns samples taken */
void hal_audio_amp(bool on);                             /* amplifier power: on only while sounding (FIRMWARE §11) */

#endif
