#include "hal_compose.h"
#include <math.h>

static uint16_t mix(uint16_t a, uint16_t b, int f)   /* f in 0..256 */
{
    int r = ((a >> 11) * (256 - f) + (b >> 11) * f) >> 8;
    int g = (((a >> 5) & 63) * (256 - f) + ((b >> 5) & 63) * f) >> 8;
    int bl = ((a & 31) * (256 - f) + (b & 31) * f) >> 8;
    return (uint16_t)(r << 11 | g << 5 | bl);
}

/* Inverse mapping with bilinear filtering: for each destination pixel find the source position. */
void hal_compose_rotate_scale(const hal_img_t *src, float sx, float sy, int angle_0p1deg, float scale,
                              hal_img_t *dst, int dx, int dy, uint16_t bg)
{
    float a = angle_0p1deg * 3.14159265f / 1800.0f, c = cosf(a) / scale, s = sinf(a) / scale;
    for (int y = 0; y < dst->h; y++) {
        uint16_t *row = dst->px + y * dst->stride;
        for (int x = 0; x < dst->w; x++) {
            float ox = x - dx + 0.5f, oy = y - dy + 0.5f;
            float u = c * ox + s * oy + sx - 0.5f, v = -s * ox + c * oy + sy - 0.5f;
            int iu = (int)floorf(u), iv = (int)floorf(v);
            if (iu < 0 || iv < 0 || iu + 1 >= src->w || iv + 1 >= src->h) { row[x] = bg; continue; }
            int fu = (int)((u - iu) * 256), fv = (int)((v - iv) * 256);
            const uint16_t *p = src->px + iv * src->stride + iu;
            row[x] = mix(mix(p[0], p[1], fu), mix(p[src->stride], p[src->stride + 1], fu), fv);
        }
    }
}
