/* display.c - see display.h */
#include <string.h>
#include "../platform/hal.h"
#include "display.h"

static uint16_t s_band[16 * LCD_W];     /* one MCU row of the image (7.5 KB) */
static int s_band_y = -1, s_band_h, s_band_w, s_mcus;

static void band_flush(void)
{
	if (s_band_y >= 0 && s_band_w > 0) {
		/* the band is stored with stride LCD_W; push it row by row if narrower */
		if (s_band_w == LCD_W) hal_lcd_push(0, s_band_y, LCD_W, s_band_h, s_band);
		else for (int r = 0; r < s_band_h; r++) hal_lcd_push(0, s_band_y + r, s_band_w, 1, &s_band[r * LCD_W]);
	}
	s_band_y = -1; s_band_w = 0;
}

static int sink(void *ctx, int x, int y, int w, int h, const uint16_t *px)
{
	(void)ctx;
	if (y != s_band_y) { band_flush(); s_band_y = y; s_band_h = h; }
	if (x < 0 || x + w > LCD_W || h > 16) return 0;           /* cannot happen (size checked) */
	for (int r = 0; r < h; r++) memcpy(&s_band[r * LCD_W + x], &px[r * w], (size_t)w * 2);
	if (x + w > s_band_w) s_band_w = x + w;
	s_mcus++;
	return 1;
}

static void fill_rect(int x, int y, int w, int h, uint16_t c)
{
	static uint16_t line[LCD_W];
	for (int i = 0; i < LCD_W; i++) line[i] = c;
	for (int r = 0; r < h; r++) hal_lcd_push(x, y + r, w, 1, line);
}

jres_t disp_jpeg(jpg_in_fn in, void *ctx, const char *tag, const char *tag_err, int *mcus)
{
	jpg_info_t info;
	jres_t r;
	s_band_y = -1; s_band_w = 0; s_mcus = 0;
	r = jpg_decode(in, ctx, sink, NULL, LCD_W, LCD_H, &info);
	band_flush();
	if (s_mcus > 0) {
		if (info.width < LCD_W) fill_rect(info.width, 0, LCD_W - info.width, LCD_H, 0);
		if (info.height < LCD_H) fill_rect(0, info.height, info.width, LCD_H - info.height, 0);
		hal_lcd_frame_done(r == JR_OK ? tag : tag_err);
	}
	if (mcus) *mcus = s_mcus;
	return r;
}

void disp_fill(uint16_t c, const char *tag)
{
	fill_rect(0, 0, LCD_W, LCD_H, c);
	hal_lcd_frame_done(tag);
}

void disp_card(uint16_t bg, uint16_t fg, const char *tag)
{
	fill_rect(0, 0, LCD_W, LCD_H, bg);
	fill_rect(80, 80, 80, 80, fg);
	hal_lcd_frame_done(tag);
}
