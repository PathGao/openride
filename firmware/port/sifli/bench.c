/* DevKit test (DEVKIT-TEST T3): `bench_rotate [n]` times the map compose path. A 544x544 RGB565 canvas is rotated
 * into the 288x344 view at the T3 angles, then the view is copied at 0 deg into a 240x320 frame; n rounds each
 * (default 10), average and worst in ms. Runs hal_compose_rotate_scale, whichever implementation is linked. */
#include <stdlib.h>
#include <rtthread.h>
#include "hal_compose.h"

static void time_one(const char *what, const hal_img_t *src, hal_img_t *dst, int angle, int n)
{
    uint32_t sum = 0, worst = 0;
    for (int i = 0; i < n; i++) {
        uint32_t t0 = rt_tick_get_millisecond();
        hal_compose_rotate_scale(src, src->w / 2.0f, src->h / 2.0f, angle, 1.0f, dst, dst->w / 2, dst->h / 2, 0);
        uint32_t dt = rt_tick_get_millisecond() - t0;
        sum += dt;
        if (dt > worst) worst = dt;
    }
    rt_kprintf("bench: %s %d.%d deg: avg %u ms, max %u ms (%d runs)\n", what, angle / 10, angle % 10,
               (unsigned)(sum / n), (unsigned)worst, n);
}

static int bench_rotate(int argc, char **argv)
{
    int n = argc > 1 ? atoi(argv[1]) : 10;
    if (n < 1) n = 1;
    hal_img_t canvas = { rt_malloc(544 * 544 * 2), 544, 544, 544 };
    hal_img_t view = { rt_malloc(288 * 344 * 2), 288, 344, 288 };
    hal_img_t frame = { rt_malloc(240 * 320 * 2), 240, 320, 240 };
    if (canvas.px && view.px && frame.px) {
        for (int y = 0; y < 544; y++)              /* a grid, so errors would show if the view were mirrored */
            for (int x = 0; x < 544; x++) canvas.px[y * 544 + x] = (x / 32 + y / 32) & 1 ? 0xFFFF : (uint16_t)(x * 31 / 544 << 11 | y * 63 / 544 << 5);
        static const int angles[] = { 0, 170, 450, 900, 1330 };
        for (unsigned i = 0; i < sizeof angles / sizeof *angles; i++) time_one("rotate 544->288x344", &canvas, &view, angles[i], n);
        time_one("copy 288x344->240x320", &view, &frame, 0, n);
    } else {
        rt_kprintf("bench: out of memory\n");
    }
    rt_free(canvas.px);
    rt_free(view.px);
    rt_free(frame.px);
    return 0;
}
MSH_CMD_EXPORT(bench_rotate, time map rotation and frame copy: bench_rotate [rounds]);
