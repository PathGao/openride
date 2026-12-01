/* Image composition, FIRMWARE §4 hal_compose. SF32 implements it with ePicasso (drv_epic);
 * hal_compose_sw.c is the software implementation for the PC simulator and chips without one. */
#ifndef OPENRIDE_HAL_COMPOSE_H
#define OPENRIDE_HAL_COMPOSE_H
#include <stdint.h>

typedef struct { uint16_t *px; int w, h, stride; } hal_img_t;   /* RGB565, stride in pixels */

/* Draw src rotated clockwise by angle_0p1deg and scaled by `scale` so that the source point (sx, sy)
 * lands on the destination point (dx, dy). Destination pixels that fall outside src get `bg`. */
void hal_compose_rotate_scale(const hal_img_t *src, float sx, float sy, int angle_0p1deg, float scale,
                              hal_img_t *dst, int dx, int dy, uint16_t bg);

#endif
