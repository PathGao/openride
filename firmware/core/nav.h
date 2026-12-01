/* Device-side navigation state, PROTOCOL §13.3 "码表侧导航状态" plus self-following when the
 * phone is gone (off-route and arrival matched on the device). The phone's navigation SDK is the
 * only judge while it is connected and fresh; the device only matches by itself otherwise. */
#ifndef OPENRIDE_NAV_H
#define OPENRIDE_NAV_H
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    NAV_NO_ROUTE,       /* 无路书 */
    NAV_FOLLOW_PHONE,   /* 跟手机: display = phone_status */
    NAV_SELF,           /* 自行跟随 */
    NAV_SELF_OFF,       /* 已偏航（手机未连接） */
    NAV_SELF_ARRIVED,   /* 已到达 (matched on the device) */
} nav_state_t;

typedef enum {
    NAV_EV_ROUTE_PART0,   /* RoutePart part 0 whose route_id differs from the held one */
    NAV_EV_NAV_STATE,     /* NavState{status, route_id} */
    NAV_EV_DISCONNECT,    /* phone link lost */
    NAV_EV_TICK,          /* now_ms, at least 1 Hz: 5 s without NavState while following the phone */
    NAV_EV_MATCH,         /* own position vs held route: off_m, to_end_m, now_ms */
    NAV_EV_USER_STOP,     /* user stops navigation on the device; phone_connected */
} nav_event_kind_t;

typedef struct {
    nav_event_kind_t kind;
    uint32_t now_ms;          /* every event; MATCH and TICK need it */
    uint32_t route_id;
    int      status;          /* openride_link_NavStatus value */
    float    off_m, to_end_m;
    bool     phone_connected;
} nav_event_t;

typedef struct {
    bool store_route;        /* keep the RoutePart's route (replaces the held one) */
    bool clear_route;
    bool send_route_request; /* RouteRequest{route_request_id} */
    uint32_t route_request_id;
    bool send_stop;          /* NavControl{STOP} */
} nav_actions_t;

/* Proposal, same as the phone's OSM engine (ANDROID §8.3): off the route for 30 m during 5 s. */
#define NAV_OFF_ROUTE_M     30.0f
#define NAV_OFF_ROUTE_MS    5000u
#define NAV_BACK_ON_ROUTE_M 20.0f   /* hysteresis */
#define NAV_ARRIVE_M        30.0f
#define NAV_PHONE_STALE_MS  5000u   /* PROTOCOL §13.3: no NavState for 5 s -> follow alone */

typedef struct {
    nav_state_t state;
    uint32_t route_id;        /* held route, 0 = none */
    int      phone_status;    /* last NavState.status while following the phone */
    uint32_t requested_for;   /* NavState route_id we already sent a RouteRequest for */
    uint32_t off_since_ms;
    uint32_t last_phone_ms;   /* last NavState or part 0 while following the phone */
    bool     off_timing;
} nav_t;

void nav_init(nav_t *n);
/* Returns false when the event is impossible in the current state (a "—" cell); nothing changes. */
bool nav_step(nav_t *n, const nav_event_t *ev, nav_actions_t *out);

#endif
