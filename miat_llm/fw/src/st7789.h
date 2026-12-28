/* st7789.h - minimal ST7789 / ILI9341 SPI driver (MIAT step 7: driver under the HAL).
 * Both controllers share the commands used here (MIPI DCS); the K10 uses it for its ILI9341. */
#pragma once
#include <stdint.h>

/* invert: 1 sends INVON (ST7789 IPS panel), 0 leaves it off (K10 ILI9341) */
void st7789_init(int sck, int mosi, int cs, int dc, int rst, uint32_t hz,
                 uint8_t madctl, int invert, int col_offset, int row_offset);
/* px: RGB565 in CPU byte order; the driver sends it MSB first */
void st7789_push(int x, int y, int w, int h, const uint16_t *px);
/* queued push: returns once px is copied (px may be reused at once); st7789_wait() = all sent.
 * Without LCD_DMA both are the blocking push. */
void st7789_push_async(int x, int y, int w, int h, const uint16_t *px);
void st7789_wait(void);
/* send a partly joined row band now, without waiting for it */
void st7789_flush(void);
/* never blocks: 1 when nothing is queued or on its way (A975 polls it) */
int st7789_idle(void);
#ifdef FAST_PATH
/* the next free DMA strip (240x16, 16-byte aligned) to be filled big-endian, and sending columns x0..x1-1 of it to row y */
uint16_t *st7789_strip(void);
void st7789_strip_send(int y, int x0, int x1);
int st7789_acquire(void);             /* strips' memory, 0 = there is none */
void st7789_release(void);            /* everything sent, strips' memory given back; the next picture takes it again */
#endif
void st7789_fill(uint16_t rgb565);
/* panels taller than the image (K10: 240x320): clear the whole panel, then move the image window */
void st7789_fill_rows(uint16_t rgb565, int rows);
void st7789_set_offset(int col_offset, int row_offset);
