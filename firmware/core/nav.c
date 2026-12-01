#include "nav.h"
#include <string.h>
#include "proto/openride/link/nav.pb.h"

#define IDLE openride_link_NavStatus_NAV_IDLE

void nav_init(nav_t *n) { memset(n, 0, sizeof *n); }

static bool self_mode(nav_state_t s) { return s == NAV_SELF || s == NAV_SELF_OFF || s == NAV_SELF_ARRIVED; }

static void go(nav_t *n, nav_state_t s)
{
    if (self_mode(s) && !self_mode(n->state)) n->off_timing = false;
    n->state = s;
}

static void clear(nav_t *n, nav_actions_t *out)
{
    out->clear_route = true;
    n->route_id = 0;
    n->requested_for = 0;
    go(n, NAV_NO_ROUTE);
}

static void nav_state_ev(nav_t *n, const nav_event_t *ev, nav_actions_t *out)
{
    bool idle = ev->status == IDLE;
    if (n->route_id && ev->route_id == n->route_id) {
        if (idle) clear(n, out);                         /* phone stopped the held route */
        else { n->phone_status = ev->status; n->last_phone_ms = ev->now_ms; go(n, NAV_FOLLOW_PHONE); }
    } else if (ev->route_id == 0) {
        if (n->state == NAV_FOLLOW_PHONE) go(n, NAV_SELF);   /* phone has no navigation: keep route, follow alone */
    } else if (ev->route_id != n->requested_for) {       /* a route we do not hold: ask once per id */
        out->send_route_request = true;
        out->route_request_id = n->route_id;
        n->requested_for = ev->route_id;
    }
}

static void match_ev(nav_t *n, const nav_event_t *ev)
{
    if (n->state == NAV_SELF_ARRIVED) return;
    bool off = ev->off_m > NAV_OFF_ROUTE_M;
    if (n->state == NAV_SELF_OFF) {
        if (ev->off_m <= NAV_BACK_ON_ROUTE_M) { n->off_timing = false; go(n, NAV_SELF); }
        return;
    }
    if (!off && ev->to_end_m <= NAV_ARRIVE_M) { go(n, NAV_SELF_ARRIVED); return; }
    if (!off) { n->off_timing = false; return; }
    if (!n->off_timing) { n->off_timing = true; n->off_since_ms = ev->now_ms; return; }
    if (ev->now_ms - n->off_since_ms >= NAV_OFF_ROUTE_MS) go(n, NAV_SELF_OFF);
}

bool nav_step(nav_t *n, const nav_event_t *ev, nav_actions_t *out)
{
    memset(out, 0, sizeof *out);
    switch (ev->kind) {
    case NAV_EV_ROUTE_PART0:
        if (ev->route_id == 0 || ev->route_id == n->route_id) return false;
        out->store_route = true;
        n->route_id = ev->route_id;
        n->requested_for = 0;
        n->phone_status = openride_link_NavStatus_NAV_ACTIVE;
        n->last_phone_ms = ev->now_ms;
        go(n, NAV_FOLLOW_PHONE);
        return true;
    case NAV_EV_NAV_STATE:
        if (ev->status != IDLE && ev->route_id == 0) return false;   /* malformed */
        nav_state_ev(n, ev, out);
        return true;
    case NAV_EV_DISCONNECT:
        if (n->state == NAV_FOLLOW_PHONE) go(n, NAV_SELF);
        return true;
    case NAV_EV_TICK:
        if (n->state == NAV_FOLLOW_PHONE && ev->now_ms - n->last_phone_ms >= NAV_PHONE_STALE_MS) go(n, NAV_SELF);
        return true;
    case NAV_EV_MATCH:
        if (n->state == NAV_NO_ROUTE) return false;
        if (self_mode(n->state)) match_ev(n, ev);
        return true;                                      /* following the phone: the phone decides */
    case NAV_EV_USER_STOP:
        if (n->state == NAV_NO_ROUTE) return false;
        out->send_stop = n->state == NAV_FOLLOW_PHONE || ev->phone_connected;
        clear(n, out);
        return true;
    }
    return false;
}
