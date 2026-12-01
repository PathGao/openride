#include "geo.h"
#include <math.h>

#define R_EARTH 6371008.8
#define D2R (3.14159265358979323846 / 180.0)

double geo_dist_m(geo_pt_t a, geo_pt_t b)
{
    double dlat = (b.lat - a.lat) * D2R, dlon = (b.lon - a.lon) * D2R;
    double h = sin(dlat / 2) * sin(dlat / 2) + cos(a.lat * D2R) * cos(b.lat * D2R) * sin(dlon / 2) * sin(dlon / 2);
    return 2 * R_EARTH * asin(sqrt(h));
}

/* Local east/north metres of b relative to a. Fine below a few km. */
static void enu(geo_pt_t a, geo_pt_t b, double *e, double *n)
{
    *e = (b.lon - a.lon) * D2R * R_EARTH * cos(a.lat * D2R);
    *n = (b.lat - a.lat) * D2R * R_EARTH;
}

static double norm360(double d) { d = fmod(d, 360.0); return d < 0 ? d + 360.0 : d; }

geo_pt_t geo_offset(geo_pt_t p, double north_m, double east_m)
{
    geo_pt_t r = { p.lat + north_m / R_EARTH / D2R,
                   p.lon + east_m / (R_EARTH * cos(p.lat * D2R)) / D2R };
    return r;
}

int geo_match(const route_t *r, geo_pt_t p, geo_match_t *out)
{
    if (!r || r->n < 2) return -1;
    double best = INFINITY, along = 0, best_along = 0, best_brg = 0;
    for (size_t i = 0; i + 1 < r->n; i++) {
        double ex, ny, px, py;
        enu(r->pts[i], r->pts[i + 1], &ex, &ny);
        enu(r->pts[i], p, &px, &py);
        double len2 = ex * ex + ny * ny, len = sqrt(len2);
        double t = len2 > 0 ? (px * ex + py * ny) / len2 : 0;
        if (t < 0) t = 0;
        if (t > 1) t = 1;
        double dx = px - t * ex, dy = py - t * ny, d = sqrt(dx * dx + dy * dy);
        if (d < best) {
            best = d;
            best_along = along + t * len;
            best_brg = norm360(atan2(ex, ny) / D2R);
        }
        along += len;
    }
    out->off_m = best;
    out->along_m = best_along;
    out->total_m = along;
    out->bearing_deg = best_brg;
    return 0;
}

geo_pt_t geo_along(const route_t *r, double along_m, double *bearing_deg)
{
    double acc = 0;
    for (size_t i = 0; i + 1 < r->n; i++) {
        double ex, ny;
        enu(r->pts[i], r->pts[i + 1], &ex, &ny);
        double len = sqrt(ex * ex + ny * ny);
        if (bearing_deg) *bearing_deg = norm360(atan2(ex, ny) / D2R);
        if (along_m <= acc + len || i + 2 == r->n) {
            double t = len > 0 ? (along_m - acc) / len : 0;
            if (t < 0) t = 0;
            if (t > 1) t = 1;
            return geo_offset(r->pts[i], t * ny, t * ex);
        }
        acc += len;
    }
    if (bearing_deg) *bearing_deg = 0;
    return r->n ? r->pts[0] : (geo_pt_t){0, 0};
}
