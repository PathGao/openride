/* Wi-Fi of the SF32LB57-MOD-WF module (AIC8800 on SDIO, the SiFli SDK driver aic8800d40-n), FIRMWARE §4 hal_wifi and
 * §8.3. The calls only queue work for the port's own thread and return at once; results come back through the event
 * callback with the gen they were asked with, so the wifi thread drops answers of an earlier power-on (core/wifi.h).
 *
 *   hal_wifi_up(gen)          supply on, driver up                  -> UP(gen, ok)
 *   hal_wifi_job(gen, job)    join the AP, run one WIFI_JOB_*       -> DONE(gen, job, ok)
 *   hal_wifi_down()           leave the AP, driver down, supply off -> OFF
 * A down cuts a job short at its next check. OFF is the only proof that the supply is off; GNSS waits for it. */
#ifndef OPENRIDE_HAL_WIFI_H
#define OPENRIDE_HAL_WIFI_H
#include <stdbool.h>
#include <stdint.h>

typedef enum { HAL_WIFI_UP, HAL_WIFI_DONE, HAL_WIFI_OFF } hal_wifi_ev_t;
typedef void (*hal_wifi_ev_fn)(hal_wifi_ev_t ev, uint32_t gen, uint8_t job, bool ok);   /* port thread: post, do not block */

/* false when the build has no Wi-Fi driver. On true the chip may still be powered from boot: an OFF follows. */
bool hal_wifi_open(hal_wifi_ev_fn fn);
void hal_wifi_up(uint32_t gen);
void hal_wifi_job(uint32_t gen, uint8_t job);
void hal_wifi_down(void);

#endif
