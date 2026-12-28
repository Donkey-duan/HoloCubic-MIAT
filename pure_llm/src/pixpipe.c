/* pixpipe.c - pixel reconstruction kernels and the driver of the accelerator.
 * See pixpipe.h. All arithmetic is done with explicit 32-bit wrap-around so the result does
 * not depend on the compiler (TJpgDec relies on int32 wrap; GCC on x86 / Xtensa wraps too). */
#include <string.h>
#include "pixpipe.h"

/* Arai-Agui-Nakajima constants of TJpgDec block_idct(), Q12 */
#define M13 5792   /* (int32_t)(1.41421*4096) */
#define M2  4433   /* (int32_t)(1.08239*4096) */
#define M4  10703  /* (int32_t)(2.61313*4096) */
#define M5  7568   /* (int32_t)(1.84776*4096) */
/* colour conversion constants of TJpgDec mcu_output(), CVACC = 1024 */
#define C_RCR 1435 /* (int)(1.402*1024) */
#define C_GCB 352  /* (int)(0.344*1024) */
#define C_GCR 731  /* (int)(0.714*1024) */
#define C_BCB 1814 /* (int)(1.772*1024) */

static inline int32_t add(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }
static inline int32_t sub(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
static inline int32_t mulsh12(int32_t a, int32_t k) { return (int32_t)((uint32_t)a * (uint32_t)k) >> 12; }

/* one 8-point 1-D inverse DCT (Arai), in place on v[0..7] with stride 1 */
static void idct8(int32_t *x)
{
	int32_t v0, v1, v2, v3, v4, v5, v6, v7, t10, t11, t12, t13;
	v0 = x[0]; v1 = x[2]; v2 = x[4]; v3 = x[6];
	t10 = add(v0, v2);
	t12 = sub(v0, v2);
	t11 = mulsh12(sub(v1, v3), M13);
	v3 = add(v3, v1);
	t11 = sub(t11, v3);
	v0 = add(t10, v3);
	v3 = sub(t10, v3);
	v1 = add(t11, t12);
	v2 = sub(t12, t11);

	v4 = x[7]; v5 = x[1]; v6 = x[5]; v7 = x[3];
	t10 = sub(v5, v4);
	t11 = add(v5, v4);
	t12 = sub(v6, v7);
	v7 = add(v7, v6);
	v5 = mulsh12(sub(t11, v7), M13);
	v7 = add(v7, t11);
	t13 = mulsh12(add(t10, t12), M5);
	v4 = sub(t13, mulsh12(t10, M2));
	v6 = sub(sub(t13, mulsh12(t12, M4)), v7);
	v5 = sub(v5, v6);
	v4 = sub(v4, v5);

	x[0] = add(v0, v7); x[7] = sub(v0, v7);
	x[1] = add(v1, v6); x[6] = sub(v1, v6);
	x[2] = add(v2, v5); x[5] = sub(v2, v5);
	x[3] = add(v3, v4); x[4] = sub(v3, v4);
}

void pp_idct_block(int32_t src[64], int16_t dst[64])
{
	int32_t col[8];
	int i, k;
	for (i = 0; i < 8; i++) {                 /* columns */
		for (k = 0; k < 8; k++) col[k] = src[8 * k + i];
		idct8(col);
		for (k = 0; k < 8; k++) src[8 * k + i] = col[k];
	}
	for (i = 0; i < 8; i++) {                 /* rows: DC offset +128 (<<8), descale 8 bits */
		int32_t *r = &src[8 * i];
		r[0] = add(r[0], 128 << 8);
		idct8(r);
		for (k = 0; k < 8; k++) dst[8 * i + k] = (int16_t)(r[k] >> 8);
	}
}

void pp_dc_fill(int32_t src0, int16_t dst[64])
{
	int16_t d = (int16_t)(src0 / 256 + 128);
	for (int i = 0; i < 64; i++) dst[i] = d;
}

static inline uint8_t clip8(int v) { return v < 0 ? 0 : (v > 255 ? 255 : (uint8_t)v); }

uint16_t pp_ycc_to_565(int yy, int cb_s, int cr_s)
{
	int cb = cb_s - 128, cr = cr_s - 128;
	uint8_t r = clip8(yy + (C_RCR * cr) / 1024);
	uint8_t g = clip8(yy - (C_GCB * cb + C_GCR * cr) / 1024);
	uint8_t b = clip8(yy + (C_BCB * cb) / 1024);
	return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

/* =====================================================================================
 * Software model of vhdl/pixpipe_top.vhd behind a register interface.
 * Registers of the entity: two coefficient / mode banks (ping-pong: the CPU loads MCU n+1
 * while the engine works on MCU n), START/FINISH handshake, 256-word pixel RAM.
 * ===================================================================================== */
static struct {
	int32_t  coef[2][PP_BLOCKS * 64];
	uint8_t  mode[2][PP_BLOCKS];
	int      load_bank;          /* bank written by CW_EN / MD_EN          */
	int      run_bank;           /* bank used by the engine                */
	int      start, finish;
	uint16_t pix[PP_PIXELS];
} hw;
static pp_stats_t s_stats;

/* --- "bus" accesses, one per register write in a real system --- */
static void hw_reset(void) { memset(&hw, 0, sizeof hw); }
static void hw_cw(int addr, int32_t v) { hw.coef[hw.load_bank][addr] = v; }
static void hw_md(int addr, int v) { hw.mode[hw.load_bank][addr] = (uint8_t)(v & 1); }
static int  hw_finish(void) { return hw.finish; }
static uint16_t hw_pr(int addr) { return hw.pix[addr]; }

static void hw_run(void)            /* what the engine computes between START and FINISH */
{
	int16_t smp[PP_BLOCKS][64];
	int32_t tmp[64];
	int b, x, y;
	for (b = 0; b < PP_BLOCKS; b++) {
		if (hw.mode[hw.run_bank][b]) {
			pp_dc_fill(hw.coef[hw.run_bank][b * 64], smp[b]);
		} else {
			memcpy(tmp, &hw.coef[hw.run_bank][b * 64], sizeof tmp);
			pp_idct_block(tmp, smp[b]);
		}
	}
	for (y = 0; y < 16; y++)
		for (x = 0; x < 16; x++) {
			int yb = (y >> 3) * 2 + (x >> 3);
			int ci = (y >> 1) * 8 + (x >> 1);
			hw.pix[y * 16 + x] = pp_ycc_to_565(smp[yb][(y & 7) * 8 + (x & 7)], smp[4][ci], smp[5][ci]);
		}
}

static void hw_start(int level)
{
	if (level && !hw.start && !hw.finish) {    /* rising START in IDLE: latch bank, run */
		hw.run_bank = hw.load_bank;
		hw.load_bank ^= 1;
		hw_run();
		hw.finish = 1;
		s_stats.busy_clk += PP_LATENCY_CLK;
		s_stats.mcus++;
	}
	if (!level) hw.finish = 0;                  /* release */
	hw.start = level;
}

/* ------------------------------------------------------------------------- driver */
void pp_drv_load(const int32_t coef[PP_BLOCKS][64], const uint8_t mode[PP_BLOCKS])
{
	for (int b = 0; b < PP_BLOCKS; b++) {
		hw_md(b, mode[b]);
		for (int i = 0; i < 64; i++) hw_cw(b * 64 + i, coef[b][i]);
	}
}

void pp_drv_start(void) { hw_start(1); }
int  pp_drv_busy(void) { return !hw_finish(); }

void pp_drv_wait(void)
{
	while (!hw_finish()) s_stats.wait_polls++;
}

void pp_drv_read(uint16_t px[PP_PIXELS])
{
	for (int i = 0; i < PP_PIXELS; i++) px[i] = hw_pr(i);
	hw_start(0);
}

const pp_stats_t *pp_drv_stats(void) { return &s_stats; }

/* reset + self test: known answer (mid grey) and a pseudo-random MCU against the kernels */
int pp_drv_init(void)
{
	static int32_t coef[PP_BLOCKS][64];
	static uint16_t px[PP_PIXELS];
	uint8_t mode[PP_BLOCKS];
	uint32_t seed = 12345;
	int b, i, x, y;

	hw_reset();
	memset(&s_stats, 0, sizeof s_stats);

	memset(coef, 0, sizeof coef);                       /* 1: DC fill, value 0 -> grey */
	memset(mode, 1, sizeof mode);
	pp_drv_load((const int32_t(*)[64])coef, mode);
	pp_drv_start();
	pp_drv_wait();
	pp_drv_read(px);
	for (i = 0; i < PP_PIXELS; i++)
		if (px[i] != 0x8410) return -1;

	for (b = 0; b < PP_BLOCKS; b++) {                   /* 2: random IDCT blocks */
		mode[b] = (uint8_t)(b == 3);
		for (i = 0; i < 64; i++) {
			seed = seed * 1103515245u + 12345u;
			coef[b][i] = (i < 10 || b == 3) ? (int32_t)((seed >> 16) % 4001) - 2000 : 0;
		}
	}
	pp_drv_load((const int32_t(*)[64])coef, mode);
	pp_drv_start();
	pp_drv_wait();
	pp_drv_read(px);
	{
		int16_t smp[PP_BLOCKS][64];
		int32_t tmp[64];
		for (b = 0; b < PP_BLOCKS; b++) {
			if (mode[b]) pp_dc_fill(coef[b][0], smp[b]);
			else { memcpy(tmp, coef[b], sizeof tmp); pp_idct_block(tmp, smp[b]); }
		}
		for (y = 0; y < 16; y++)
			for (x = 0; x < 16; x++) {
				int ci = (y >> 1) * 8 + (x >> 1);
				uint16_t e = pp_ycc_to_565(smp[(y >> 3) * 2 + (x >> 3)][(y & 7) * 8 + (x & 7)], smp[4][ci], smp[5][ci]);
				if (px[y * 16 + x] != e) return -2;
			}
	}
	memset(&s_stats, 0, sizeof s_stats);
	return 0;
}
