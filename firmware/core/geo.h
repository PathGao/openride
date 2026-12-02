/* WGS-84 helpers for short distances (route matching, dead reckoning). */
#ifndef OPENRIDE_GEO_H
#define OPENRIDE_GEO_H
#include <stddef.h>

typedef struct { double lat, lon; } geo_pt_t;

/* A route polyline. Storage belongs to the caller (nav). */
typedef struct { const geo_pt_t *pts; size_t n; } route_t;

typedef struct {
    double off_m;       /* distance from the point to the nearest spot on the route */
    double along_m;     /* route distance from the start to that spot */
    double total_m;     /* route length */
    double bearing_deg; /* direction of the matched segment, clockwise from north */
} geo_match_t;

double   geo_dist_m(geo_pt_t a, geo_pt_t b);
geo_pt_t geo_offset(geo_pt_t p, double north_m, double east_m);
/* Returns 0 on success, -1 for a route with fewer than 2 points. Nearest spot on the whole route. */
int      geo_match(const route_t *r, geo_pt_t p, geo_match_t *out);
/* Progress tracking: only spots from GEO_NEAR_BACK_M before to GEO_NEAR_AHEAD_M after prev_along_m, so a loop's
 * finish or a road ridden twice does not jump to the other pass. Farther than GEO_REACQUIRE_M from that window,
 * or prev_along_m < 0, it searches the whole route like geo_match. */
#define GEO_NEAR_BACK_M   150.0
#define GEO_NEAR_AHEAD_M  5000.0
#define GEO_REACQUIRE_M   200.0
int      geo_match_near(const route_t *r, geo_pt_t p, double prev_along_m, geo_match_t *out);
/* Point at along_m from the route start (clamped); *bearing_deg may be NULL. */
geo_pt_t geo_along(const route_t *r, double along_m, double *bearing_deg);

#endif
