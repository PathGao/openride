/* The light block above the screen, the way docs/design/light-preview.html draws it: the device front in the
 * preview's units (464 x 780, screen at 34,206 size 396x528); the trapezoid block with the mood-piece window, split
 * by two ribs into left shoulder, top and right shoulder; the physical LEDs spread along each zone's axis with the
 * json's Gaussian kernel (sigma, zone leak, seam dimming), a smoked cover and a halo. Scaled so the screen is exactly
 * the panel's pixels and the LVGL frame is copied in 1:1. Geometry constants match the preview's OUTER, WIN, RIB, AX.
 * The 3.5" 320x480 panel is taller for the same width (2:3 against 3:4), so its body grows downwards only: the light
 * block on top is the same part on both shells. */
#include <math.h>
#include <string.h>
#include "sim.h"

#define OX 50.0f                       /* margin around the device, preview units */
#define OY 50.0f
#define STOPS 64

static const float OUTER[4][2] = { { 0, 176 }, { 118, 0 }, { 346, 0 }, { 464, 176 } };
static const float WIN[4][2] = { { 128, 176 }, { 168, 72 }, { 296, 72 }, { 336, 176 } };
static const float MOOD[4][2] = { { 138, 176 }, { 176, 82 }, { 288, 82 }, { 326, 176 } };
static const float RIB[2] = { 128, 336 };
static const float AX[3][2][2] = { { { 64, 176 }, { 123, 6 } }, { { 128, 38 }, { 336, 38 } }, { { 341, 6 }, { 400, 176 } } };
/* each zone's area, the preview's ZPOLY: the block cut at the ribs, the window taken out of the top */
static const float ZPOLY[3][6][2] = {
    { { 0, 176 }, { 118, 0 }, { 128, 0 }, { 128, 176 } },
    { { 128, 0 }, { 336, 0 }, { 336, 176 }, { 296, 72 }, { 168, 72 }, { 128, 176 } },
    { { 336, 0 }, { 346, 0 }, { 464, 176 }, { 336, 176 } },
};
static const int ZN[3] = { 4, 6, 4 };
/* body bottom: 780 for the 3:4 panel; the screen ends 46 units above it */
static float body_bottom(int sw, int sh) { return 206 + 396.0f * (float)sh / (float)sw + 46; }

void sim_light_size(int sw, int sh, int *w, int *h)
{
    float s = (float)sw / 396;
    *w = (int)ceilf((464 + 2 * OX) * s);
    *h = (int)ceilf((body_bottom(sw, sh) + 2 * OY) * s);
}

typedef struct { float r, g, b, ve; } stop_t;

static float seg_dist(float px, float py, const float *a, const float *b, float *t)
{
    float dx = b[0] - a[0], dy = b[1] - a[1], u = ((px - a[0]) * dx + (py - a[1]) * dy) / (dx * dx + dy * dy);
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    if (t) *t = u;
    float x = a[0] + u * dx - px, y = a[1] + u * dy - py;
    return sqrtf(x * x + y * y);
}

static bool inside(const float (*poly)[2], int n, float x, float y)
{
    bool in = false;
    for (int i = 0, j = n - 1; i < n; j = i++)
        if ((poly[i][1] > y) != (poly[j][1] > y) && x < (poly[j][0] - poly[i][0]) * (y - poly[i][1]) / (poly[j][1] - poly[i][1]) + poly[i][0])
            in = !in;
    return in;
}

static float poly_dist(const float (*poly)[2], int n, float x, float y)
{
    float d = 1e9f;
    for (int i = 0; i < n; i++) d = fminf(d, seg_dist(x, y, poly[i], poly[(i + 1) % n], NULL));
    return d;
}

/* Colour and level along each zone (light-preview buildLayout + paint). */
static void soft(const light_px_t *ph, int layout, float scale, stop_t st[3][STOPS])
{
    const light_layout_t *L = &light_def.layouts[layout];
    float len[3], s0[3] = { 0 };
    int per[3] = { 0 }, zone[LIGHT_MAX_PHYS], k[LIGHT_MAX_PHYS];
    for (int z = 0; z < 3; z++) len[z] = hypotf(AX[z][1][0] - AX[z][0][0], AX[z][1][1] - AX[z][0][1]);
    s0[1] = len[0]; s0[2] = len[0] + len[1];
    for (int i = 0; i < L->n; i++) {
        int first = 0;
        while (!(L->map[i] >> first & 1)) first++;
        zone[i] = light_def.zone_of[first];
        k[i] = per[zone[i]]++;
    }
    for (int z = 0; z < 3; z++)
        for (int j = 0; j < STOPS; j++) {
            float t = (float)j / (STOPS - 1), s = s0[z] + t * len[z], norm = 0, a = 0, rgb[3] = { 0 };
            for (int i = 0; i < L->n; i++) {
                int zi = zone[i];
                float pitch = len[zi] / (float)per[zi], ps = s0[zi] + ((float)k[i] + 0.5f) / (float)per[zi] * len[zi];
                float sg = light_def.soft_sigma * pitch, g = expf(-(s - ps) * (s - ps) / (2 * sg * sg));
                if (zi == z) norm += g; else g *= light_def.soft_leak;
                float q = g * ph[i].v;
                a += q; rgb[0] += q * ph[i].r; rgb[1] += q * ph[i].g; rgb[2] += q * ph[i].b;
            }
            float e = fminf(1, fminf(t, 1 - t) * (float)per[z] / 0.5f), sm = e * e * (3 - 2 * e);
            float taper = 1 - light_def.soft_seam * (1 - sm);
            st[z][j].ve = fminf(1, norm > 0 ? a / norm * taper * scale : 0);
            st[z][j].r = a > 1e-6f ? rgb[0] / a : 0; st[z][j].g = a > 1e-6f ? rgb[1] / a : 0; st[z][j].b = a > 1e-6f ? rgb[2] / a : 0;
        }
}

/* colour and level at position t (0..1) along a zone's axis */
static void sample(const stop_t *st, float t, float c[3], float *ve)
{
    float jf = t * (STOPS - 1);
    int j = (int)jf;
    if (j >= STOPS - 1) j = STOPS - 2;
    float u = jf - (float)j;
    const stop_t *a = &st[j], *b = &st[j + 1];
    *ve = a->ve + (b->ve - a->ve) * u;
    c[0] = a->r + (b->r - a->r) * u; c[1] = a->g + (b->g - a->g) * u; c[2] = a->b + (b->b - a->b) * u;
}

static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static void mixc(float *o, float r, float g, float b, float a) { o[0] += (r - o[0]) * a; o[1] += (g - o[1]) * a; o[2] += (b - o[2]) * a; }

void sim_light_render(const light_px_t f[LIGHT_NL], int layout, float scale, bool night, int sw, int sh,
                      const uint16_t *screen, uint8_t *rgb)
{
    light_px_t ph[LIGHT_MAX_PHYS];
    stop_t st[3][STOPS];
    light_phys(f, layout, ph);
    soft(ph, layout, scale, st);
    const float bg[3] = { night ? 18 : 232, night ? 19 : 230, night ? 23 : 225 };
    const float base[3] = { night ? 0x12 : 0x3b, night ? 0x13 : 0x3e, night ? 0x17 : 0x45 };   /* smoked cover */
    float halo = night ? 1.0f : 0.5f;
    const float S = (float)sw / 396, bot = body_bottom(sw, sh);   /* preview units -> pixels */
    const float BODY[6][2] = { { 0, 176 }, { 118, 0 }, { 346, 0 }, { 464, 176 }, { 464, bot }, { 0, bot } };
    int W, H;
    sim_light_size(sw, sh, &W, &H);
    for (int py = 0; py < H; py++)
        for (int px = 0; px < W; px++) {
            float x = (float)px / S - OX, y = (float)py / S - OY, o[3] = { bg[0], bg[1], bg[2] };
            if (inside(BODY, 6, x, y) || poly_dist(BODY, 6, x, y) <= 17) { o[0] = 0x2b; o[1] = 0x2e; o[2] = 0x34; }
            bool win = inside(WIN, 4, x, y), block = inside(OUTER, 4, x, y) && !win;
            if (win) { o[0] = 0x3a; o[1] = 0x3d; o[2] = 0x44; }
            if (inside(MOOD, 4, x, y)) mixc(o, 0xc9, 0x8a, 0x4b, 0.9f);
            if (hypotf(x - 232, y - 108) <= 7) { o[0] = o[1] = o[2] = 17; }
            /* Inside the block the ribs pick the zone. Every zone also blooms from its own area (the preview blurs each
             * zone's polygon), so the halo outside fades from each zone's edge instead of stopping at the rib lines. */
            int bz = x < RIB[0] ? 0 : x > RIB[1] ? 2 : 1;
            if (block) { o[0] = base[0]; o[1] = base[1]; o[2] = base[2]; }
            for (int z = 0; z < 3; z++) {
                float d = block ? (z == bz ? 0 : 1e9f) : poly_dist(ZPOLY[z], ZN[z], x, y);
                if (d >= 70) continue;
                float bt, c[3], ve;
                seg_dist(x, y, AX[z][0], AX[z][1], &bt);
                sample(st[z], bt, c, &ve);
                if (block) {
                    float edge = clamp01(fminf(poly_dist(OUTER, 4, x, y), fminf(fabsf(x - RIB[0]), fabsf(x - RIB[1]))) / 8);
                    mixc(o, c[0], c[1], c[2], clamp01(ve * 1.7f) * (0.75f + 0.25f * edge));
                    mixc(o, 255, 255, 255, 0.25f * ve * edge);
                }
                float bloom = expf(-d * d / (2 * 26.0f * 26.0f)) * halo * clamp01(ve * 1.7f) * (block ? 0.5f : 1);
                for (int k = 0; k < 3; k++) o[k] = 255 - (255 - o[k]) * (1 - c[k] / 255 * bloom);   /* screen blend */
            }
            uint8_t *d = &rgb[3 * (py * W + px)];
            for (int k = 0; k < 3; k++) d[k] = (uint8_t)(o[k] < 0 ? 0 : o[k] > 255 ? 255 : o[k] + 0.5f);
        }
    /* the screen, 1:1 */
    int sx = (int)lroundf((34 + OX) * S), sy = (int)lroundf((206 + OY) * S);
    for (int y = 0; y < sh; y++)
        for (int x = 0; x < sw; x++) {
            uint8_t *d = &rgb[3 * ((sy + y) * W + sx + x)];
            if (!screen) { d[0] = d[1] = d[2] = 10; continue; }
            uint16_t p = screen[y * sw + x];
            d[0] = (uint8_t)((p >> 11) * 255 / 31); d[1] = (uint8_t)(((p >> 5) & 63) * 255 / 63); d[2] = (uint8_t)((p & 31) * 255 / 31);
        }
}
