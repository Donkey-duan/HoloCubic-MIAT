/* hw_accel.c - bit-exact behavioural model of the pixel-reconstruction accelerator.
 * Arithmetic follows TJpgDec R0.03 (JD_FASTDECODE = 1, JD_FORMAT = 1, scale 0)
 * exactly, including C integer division (truncation toward zero).
 * Clock counts follow vhdl/pixpipe_top.vhd (checked against the GHDL run).
 */
#include <string.h>
#include "hw_accel.h"
#include "../jpeg/tjpgd.h"

/* clocks per block / per MCU, measured with GHDL (vhdl/tb_pixpipe.vhd, 6750 MCUs):
 * latency = 262 + 4 * dc_blocks + 19 * idct_blocks  (286 .. 376 clocks per MCU) */
#define CLK_IDCT_BLOCK   19u   /* 5310 -> 5311 (8 clk) -> 5312 (8 clk) -> 5313, parent 531/532 */
#define CLK_DC_BLOCK      4u   /* 5310 -> 5314 -> 5313, parent 531/532                         */
#define CLK_COLOR       259u   /* 5330 -> 5331 (256 px + 2 pipeline stages) -> 5332            */
#define CLK_TOP           3u   /* 530 -> 531, 533 -> 534 FINISH                                  */

static int32_t s_coef[PP_NBLK][64];
static uint8_t s_mode[PP_NBLK];
static int16_t s_yuv[PP_NBLK * 64];
static uint16_t s_pix[PP_NPIX];
static int s_start, s_finish;
static uint32_t s_clk_last;
static uint64_t s_clk_total;

static uint8_t clip8(int v) { return v < 0 ? 0 : (v > 255 ? 255 : (uint8_t)v); }

void pp_color_ref(const int16_t mcubuf[PP_NBLK * 64], uint16_t out[PP_NPIX], int swap)
{
	const int CVACC = 1024;
	int iy, ix, yy, cb, cr, yi, ci;
	uint8_t r, g, b;
	uint16_t w;
	for (iy = 0; iy < 16; iy++) {
		for (ix = 0; ix < 16; ix++) {
			yi = (iy >= 8 ? 128 : 0) + (ix >= 8 ? 64 : 0) + (iy & 7) * 8 + (ix & 7);
			ci = 256 + (iy >> 1) * 8 + (ix >> 1);
			yy = mcubuf[yi];
			cb = mcubuf[ci] - 128;
			cr = mcubuf[ci + 64] - 128;
			r = clip8(yy + ((int)(1.402 * CVACC) * cr) / CVACC);
			g = clip8(yy - ((int)(0.344 * CVACC) * cb + (int)(0.714 * CVACC) * cr) / CVACC);
			b = clip8(yy + ((int)(1.772 * CVACC) * cb) / CVACC);
			w = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
			out[iy * 16 + ix] = swap ? (uint16_t)((w << 8) | (w >> 8)) : w;
		}
	}
}

void hw_pp_load(const int32_t coef[PP_NBLK][64], const uint8_t mode[PP_NBLK])
{
	memcpy(s_coef, coef, sizeof s_coef);
	memcpy(s_mode, mode, sizeof s_mode);
}

static void run_mcu(void)
{
	int blk, i, d;
	int32_t tmp[64];
	uint32_t clk = CLK_TOP;
	for (blk = 0; blk < PP_NBLK; blk++) {
		if (s_mode[blk] == JD_BLK_DCFILL) {
			d = (int16_t)((s_coef[blk][0] / 256) + 128);
			for (i = 0; i < 64; i++) s_yuv[blk * 64 + i] = (int16_t)d;
			clk += CLK_DC_BLOCK;
		} else {
			memcpy(tmp, s_coef[blk], sizeof tmp);
			jd_block_idct(tmp, &s_yuv[blk * 64]);
			clk += CLK_IDCT_BLOCK;
		}
	}
	pp_color_ref(s_yuv, s_pix, 0);
	clk += CLK_COLOR;
	s_clk_last = clk;
	s_clk_total += clk;
}

void hw_pp_start(int level)
{
	if (level && !s_start) {      /* rising edge: the accelerator leaves 530 */
		run_mcu();
		s_finish = 1;             /* FINISH within one scan: CLK_* << clocks per scan */
	}
	if (!level) s_finish = 0;     /* /START: back to the initial step 530 */
	s_start = level;
}

int hw_pp_finish(void) { return s_finish; }
const uint16_t *hw_pp_pixels(void) { return s_pix; }
uint32_t hw_pp_clocks_last(void) { return s_clk_last; }
uint64_t hw_pp_clocks_total(void) { return s_clk_total; }
