/* display.h - drawing JPEG output on the 240x240 LCD through hal_lcd_push(), one MCU row
 * (240 x 16 pixels) at a time, and a few full-screen helpers. */
#ifndef DISPLAY_H
#define DISPLAY_H
#include <stdint.h>
#include "jpeg_dec.h"

#define LCD_W 240
#define LCD_H 240

/* decodes a JPEG to the screen at (0,0); areas not covered by a smaller image are cleared.
 * Calls hal_lcd_frame_done(tag) when anything was drawn (tag_err on a decoding error).
 * Returns the decoder result; *mcus (optional) receives the number of MCUs drawn. */
jres_t disp_jpeg(jpg_in_fn in, void *ctx, const char *tag, const char *tag_err, int *mcus);
void disp_fill(uint16_t rgb565, const char *tag);
/* solid screen with a centred square, used when a menu card cannot be shown */
void disp_card(uint16_t bg, uint16_t fg, const char *tag);

#endif
