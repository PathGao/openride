/* Light edge LED driver, FIRMWARE §4 hal_leds: an I2C driver with one PWM channel per colour (18 for 6 RGB LEDs,
 * design/light.md §1). The part is not chosen yet (BOM): the SF32 port answers false until it is. */
#ifndef OPENRIDE_HAL_LEDS_H
#define OPENRIDE_HAL_LEDS_H
#include <stdbool.h>
#include <stdint.h>

bool hal_leds_init(uint8_t channel_ma);                  /* full-scale current per channel; false: no driver */
void hal_leds_set(const uint8_t (*rgb)[3], int n);       /* 8-bit PWM, gamma already applied */
void hal_leds_sleep(bool sleep);                         /* shutdown mode when dark for over 1 s (light.md §7) */

#endif
