/* PROTOCOL §13.3 device-side navigation table, cell by cell, and self-following. */
#include "check.h"
#include "nav.h"
#include "proto/openride/link/nav.pb.h"

#define IDLE   openride_link_NavStatus_NAV_IDLE
#define ACTIVE openride_link_NavStatus_NAV_ACTIVE
#define OFF    openride_link_NavStatus_NAV_OFF_ROUTE

static nav_t n;
static nav_actions_t a;

static bool part0(uint32_t id) { nav_event_t e = { .kind = NAV_EV_ROUTE_PART0, .route_id = id }; return nav_step(&n, &e, &a); }
static bool st(int status, uint32_t id) { nav_event_t e = { .kind = NAV_EV_NAV_STATE, .status = status, .route_id = id }; return nav_step(&n, &e, &a); }
static bool stale(void) { nav_event_t e = { .kind = NAV_EV_DISCONNECT }; return nav_step(&n, &e, &a); }
static bool tick(uint32_t now) { nav_event_t e = { .kind = NAV_EV_TICK, .now_ms = now }; return nav_step(&n, &e, &a); }
static bool st_at(int status, uint32_t id, uint32_t now) { nav_event_t e = { .kind = NAV_EV_NAV_STATE, .status = status, .route_id = id, .now_ms = now }; return nav_step(&n, &e, &a); }
static bool match(float off, float to_end, uint32_t now) { nav_event_t e = { .kind = NAV_EV_MATCH, .off_m = off, .to_end_m = to_end, .now_ms = now }; return nav_step(&n, &e, &a); }
static bool stop(bool conn) { nav_event_t e = { .kind = NAV_EV_USER_STOP, .phone_connected = conn }; return nav_step(&n, &e, &a); }

static void in_phone(uint32_t id) { nav_init(&n); part0(id); }
static void in_self(uint32_t id) { in_phone(id); stale(); }

static void row_no_route(void)
{
    nav_init(&n);
    CHECK(part0(5) && a.store_route && n.state == NAV_FOLLOW_PHONE && n.route_id == 5);
    nav_init(&n);
    CHECK(st(IDLE, 0) && n.state == NAV_NO_ROUTE && !a.send_route_request);
    CHECK(st(ACTIVE, 9) && a.send_route_request && a.route_request_id == 0);
    CHECK(st(ACTIVE, 9) && !a.send_route_request);                 /* once per route_id */
    CHECK(st(ACTIVE, 10) && a.send_route_request);
    CHECK(stale() && n.state == NAV_NO_ROUTE);
    CHECK(!match(0, 100, 0));                                       /* "—" cells are rejected */
    CHECK(!stop(true));
    CHECK(!st(ACTIVE, 0));                                          /* active without a route id: malformed */
}

static void row_follow_phone(void)
{
    in_phone(5);
    CHECK(part0(6) && a.store_route && n.route_id == 6 && n.state == NAV_FOLLOW_PHONE);
    in_phone(5);
    CHECK(st(OFF, 5) && n.phone_status == OFF && n.state == NAV_FOLLOW_PHONE);
    in_phone(5);
    CHECK(st(IDLE, 5) && a.clear_route && n.state == NAV_NO_ROUTE);
    in_phone(5);
    CHECK(st(IDLE, 0) && !a.clear_route && n.state == NAV_SELF && n.route_id == 5);
    in_phone(5);
    CHECK(st(ACTIVE, 7) && a.send_route_request && a.route_request_id == 5);
    CHECK(st(ACTIVE, 7) && !a.send_route_request);
    in_phone(5);
    CHECK(stale() && n.state == NAV_SELF);
    in_phone(5);
    CHECK(match(500, 100, 0) && n.state == NAV_FOLLOW_PHONE);      /* the phone decides */
    in_phone(5);
    CHECK(stop(true) && a.send_stop && a.clear_route && n.state == NAV_NO_ROUTE);
    CHECK(part0(5) && part0(5) == false);                           /* same id part 0 is not a new route */
}

static void row_self(void)
{
    in_self(5);
    CHECK(part0(6) && a.store_route && n.state == NAV_FOLLOW_PHONE);
    in_self(5);
    CHECK(st(ACTIVE, 5) && n.state == NAV_FOLLOW_PHONE && n.phone_status == ACTIVE);
    in_self(5);
    CHECK(st(IDLE, 5) && a.clear_route && n.state == NAV_NO_ROUTE);
    in_self(5);
    CHECK(st(IDLE, 0) && n.state == NAV_SELF && !a.clear_route);
    in_self(5);
    CHECK(st(ACTIVE, 8) && a.send_route_request && a.route_request_id == 5 && n.state == NAV_SELF);
    in_self(5);
    CHECK(stale() && n.state == NAV_SELF);
    in_self(5);
    CHECK(stop(false) && a.clear_route && !a.send_stop && n.state == NAV_NO_ROUTE);
    in_self(5);
    CHECK(stop(true) && a.send_stop);
}

static void self_off_route_needs_5s(void)
{
    in_self(5);
    match(40, 900, 1000);
    CHECK_EQ(n.state, NAV_SELF);
    match(40, 900, 5999);
    CHECK_EQ(n.state, NAV_SELF);
    match(40, 900, 6000);
    CHECK_EQ(n.state, NAV_SELF_OFF);
    match(25, 900, 7000);                                           /* hysteresis: 25 m is not back yet */
    CHECK_EQ(n.state, NAV_SELF_OFF);
    match(10, 900, 8000);
    CHECK_EQ(n.state, NAV_SELF);
}

static void self_brief_excursion_resets_timer(void)
{
    in_self(5);
    match(40, 900, 0);
    match(10, 900, 3000);
    match(40, 900, 4000);
    match(40, 900, 8000);
    CHECK_EQ(n.state, NAV_SELF);                                    /* only 4 s since the timer restarted */
    match(40, 900, 9000);
    CHECK_EQ(n.state, NAV_SELF_OFF);
}

static void self_arrival(void)
{
    in_self(5);
    match(10, 20, 0);
    CHECK_EQ(n.state, NAV_SELF_ARRIVED);
    in_self(5);
    match(100, 0, 0);                                               /* far from the route near its end: not arrived */
    CHECK_EQ(n.state, NAV_SELF);
    in_self(5);
    match(40, 900, 0);
    match(40, 900, 6000);
    match(5, 10, 7000);                                             /* back on route first, then arrival */
    CHECK_EQ(n.state, NAV_SELF);
    match(5, 10, 8000);
    CHECK_EQ(n.state, NAV_SELF_ARRIVED);
    CHECK(st(ACTIVE, 5) && n.state == NAV_FOLLOW_PHONE);           /* phone back: it decides again */
}

/* PROTOCOL §13.3: 5 s without NavState (frozen or killed App, link still up) -> follow alone. */
static void phone_silent_5s_self_follows(void)
{
    nav_init(&n);
    nav_event_t p = { .kind = NAV_EV_ROUTE_PART0, .route_id = 5, .now_ms = 1000 };
    nav_step(&n, &p, &a);
    st_at(ACTIVE, 5, 2000);
    CHECK(tick(6999) && n.state == NAV_FOLLOW_PHONE);
    CHECK(tick(7000) && n.state == NAV_SELF && n.route_id == 5);
    CHECK(st_at(ACTIVE, 5, 8000) && n.state == NAV_FOLLOW_PHONE);   /* NavState again: back to the phone */
    st_at(ACTIVE, 9, 9000);                                         /* another route: not fresh for the held one */
    CHECK(tick(13000) && n.state == NAV_SELF);
    in_self(5);
    CHECK(tick(100000) && n.state == NAV_SELF);                     /* only FOLLOW_PHONE times out */
    nav_init(&n);
    CHECK(tick(100000) && n.state == NAV_NO_ROUTE);
}

/* L4: a late NavState for the old route after a new part 0 asks for the route once. */
static void late_navstate_for_old_route(void)
{
    in_phone(5);
    part0(6);
    CHECK(st(OFF, 5) && a.send_route_request && a.route_request_id == 6);
    CHECK(n.state == NAV_FOLLOW_PHONE && n.route_id == 6);
    CHECK(st(OFF, 5) && !a.send_route_request);
}

int main(void)
{
    RUN(row_no_route);
    RUN(row_follow_phone);
    RUN(row_self);
    RUN(self_off_route_needs_5s);
    RUN(self_brief_excursion_resets_timer);
    RUN(self_arrival);
    RUN(phone_silent_5s_self_follows);
    RUN(late_navstate_for_old_route);
    return DONE();
}
