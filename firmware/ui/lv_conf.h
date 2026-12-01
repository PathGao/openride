/* LVGL 9.4 configuration shared by the PC simulator and the device (firmware/project). Only differences
 * from lv_conf_template.h are listed. Colour depth matches the RGB565 panel. */
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB
#define LV_USE_FLOAT 1
#define LV_USE_FONT_COMPRESSED 1
#define LV_FONT_MONTSERRAT_14 0
#define LV_FONT_DEFAULT &ui_font_lat14
#define LV_FONT_CUSTOM_DECLARE LV_FONT_DECLARE(ui_font_lat14)
#define LV_USE_FS_MEMFS 1               /* lv_binfont_create_from_buffer reads the 16 px font through it */
#define LV_FS_MEMFS_LETTER 'M'
#define LV_USE_THEME_DEFAULT 0
#define LV_BUILD_EXAMPLES 0
#define LV_BUILD_DEMOS 0

#ifdef OPENRIDE_DEVICE
/* LVGL's own heap, placed in PSRAM (FIRMWARE §10.1): SRAM is 512 KB and the map draw buffer alone is 140 to 290 KB. */
#define LV_USE_STDLIB_MALLOC LV_STDLIB_BUILTIN
#define LV_MEM_SIZE (OPENRIDE_LV_MEM_KB * 1024)   /* project/SConscript: 4 MB on 57, whose 3.5" layout loads the 21 px table */
#define LV_ATTRIBUTE_LARGE_RAM_ARRAY __attribute__((section(".bss.l2_non_ret_bss_lvgl")))   /* .bss.: no bytes in the image */
#define LV_USE_LODEPNG 0
#else
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_LODEPNG 1                /* only its PNG encoder is used, for screenshots */
#endif

#ifdef OPENRIDE_SDL
#define LV_USE_SDL 1
#define LV_SDL_INCLUDE_PATH <SDL.h>
#define LV_SDL_RENDER_MODE LV_DISPLAY_RENDER_MODE_DIRECT
#define LV_SDL_BUF_COUNT 1
#define LV_SDL_ACCELERATED 1
#define LV_SDL_FULLSCREEN 0
#define LV_SDL_DIRECT_EXIT 1
#define LV_SDL_MOUSEWHEEL_MODE LV_SDL_MOUSEWHEEL_MODE_ENCODER
#endif

#endif
