#pragma once
#include <stdint.h>
#define LED_MODE_RGB 0
#define LED_MODE_HSV 1
struct RgbParam { uint8_t mode, a, b, c, d, e, f; int8_t g, h, i; uint16_t lo, hi; uint8_t step; int time; };
inline bool set_rgb_and_run(RgbParam *) { return true; }          /* the light in the base is off on this cube */
