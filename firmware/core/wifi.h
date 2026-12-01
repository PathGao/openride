/* Wi-Fi jobs and the Wi-Fi / GNSS exclusion (FIRMWARE §8.3, DESIGN「Wi-Fi」).
 * Wi-Fi never runs while a ride is recorded: a request during a ride waits until it ends, and a ride that starts while
 * Wi-Fi works switches Wi-Fi off and keeps its jobs. GNSS may only be powered while Wi-Fi is off. Both rules follow
 * from the one state, so no step can leave both radios on.
 *
 *   state      Wi-Fi supply   GNSS allowed   meaning
 *   OFF        off            yes            nothing to do
 *   QUEUED     off            yes            jobs wait for the ride to end
 *   STARTING   on             no             powered, waiting for READY of this power-on (gen)
 *   ACTIVE     on             no             one job at a time, lowest bit first
 *
 * Every power-on takes a new gen; hal_wifi answers UP (READY or FAILED) and DONE with the gen it was asked with, so a
 * reply from an earlier power-on (a ride started in between) is dropped. Pure logic: wifi_step only changes the
 * state. */
#ifndef OPENRIDE_WIFI_H
#define OPENRIDE_WIFI_H
#include <stdbool.h>
#include <stdint.h>

typedef enum { WIFI_OFF, WIFI_QUEUED, WIFI_STARTING, WIFI_ACTIVE } wifi_state_t;

/* Jobs, one bit each. */
enum { WIFI_JOB_MAP = 1u << 0, WIFI_JOB_UPLOAD = 1u << 1, WIFI_JOB_OTA = 1u << 2, WIFI_JOB_ALL = 7 };

typedef enum {
    WIFI_EV_REQUEST,      /* jobs to do; `riding` = a ride is being recorded now */
    WIFI_EV_RIDE_START,
    WIFI_EV_RIDE_END,     /* saved */
    WIFI_EV_READY,        /* driver up, gen echoed */
    WIFI_EV_DONE,         /* job finished (ok or not), gen echoed */
    WIFI_EV_FAILED,       /* driver did not come up, gen echoed */
} wifi_ev_type_t;

typedef struct {
    wifi_ev_type_t type;
    uint8_t jobs;         /* REQUEST: bits to add; DONE: the job */
    bool riding;          /* REQUEST */
    bool ok;              /* DONE */
    uint32_t gen;         /* READY, DONE */
} wifi_ev_t;

typedef struct {
    wifi_state_t state;
    uint8_t jobs;         /* still to do, the running one included */
    uint8_t running;      /* job sent in ACTIVE, 0 = none yet */
    uint32_t gen;         /* of the current or last power-on */
    uint8_t failed;       /* jobs that ended not ok since the last wifi_take_failed */
} wifi_t;

void wifi_init(wifi_t *w);
/* A ride-time REQUEST while Wi-Fi is on parks it like RIDE_START: the caller reads `riding` from the rec snapshot,
 * which can turn before the ride edge reaches this machine. Replies of an old gen change nothing. Returns false only
 * for an unknown event. After a step, hand wifi->running to hal_wifi if it changed. */
bool wifi_step(wifi_t *w, const wifi_ev_t *ev);
static inline bool wifi_power(const wifi_t *w) { return w->state == WIFI_STARTING || w->state == WIFI_ACTIVE; }
static inline bool wifi_gnss_allowed(const wifi_t *w) { return !wifi_power(w); }
uint8_t wifi_take_failed(wifi_t *w);

#endif
