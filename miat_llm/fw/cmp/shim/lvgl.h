/* shim/lvgl.h - only the names the original's headers mention; nothing is drawn with LVGL here */
#pragma once
#include <stdint.h>
typedef struct { const void *data; } lv_img_dsc_t;
typedef struct _lv_indev lv_indev_t;
typedef int lv_indev_state_t;
