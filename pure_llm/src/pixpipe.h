/* pixpipe.h - pixel reconstruction (inverse DCT + YCbCr->RGB565) of the JPEG decoder.
 *
 * Two layers:
 *   1. Arithmetic kernels (pp_idct_block, pp_dc_fill, pp_ycc_to_565): bit-exact with TJpgDec
 *      R0.03 (JD_FORMAT 1, JD_FASTDECODE 1) block_idct() / mcu_load() DC fill / mcu_output().
 *      They are the specification of the VHDL accelerator vhdl/pixpipe_top.vhd.
 *   2. Driver of the accelerator (pp_drv_*): the register-level protocol of ACCEL_SPEC.md
 *      (load coefficients + mode bits, START, wait FINISH, read 256 pixels, release).
 *      The board has no FPGA, so the driver talks to a cycle-counting software model of the
 *      VHDL entity (same FSM, same latency); a real SoC would replace pp_hw_* by MMIO accesses.
 */
#ifndef PIXPIPE_H
#define PIXPIPE_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- arithmetic kernels ------------------------------------------------------------ */
/* src: 64 int32 (de-quantised, Arai-prescaled, raster order); src is used as scratch.
 * dst: 64 samples (int16, level-shifted by +128, NOT clipped - like TJpgDec FASTDECODE>=1) */
void pp_idct_block(int32_t src[64], int16_t dst[64]);
/* DC-only block: every sample = (int16)(src0 / 256 + 128)  (C division, truncation) */
void pp_dc_fill(int32_t src0, int16_t dst[64]);
/* one pixel: Y sample and the Cb/Cr samples (as stored in the MCU buffer, offset +128) */
uint16_t pp_ycc_to_565(int yy, int cb_s, int cr_s);

/* ---- accelerator driver (one 4:2:0 MCU = 6 blocks Y0 Y1 Y2 Y3 Cb Cr -> 16x16 RGB565) ---- */
#define PP_BLOCKS     6
#define PP_PIXELS     256
/* fixed latency of the accelerator in clocks, START high -> FINISH high (see vhdl/):
 * 1 (take bank) + 6 blocks x 16 (8 column + 8 row clocks) + 64 (colour, 2x2 pixels/clock) */
#define PP_LATENCY_CLK 161

typedef struct {
	uint32_t mcus;          /* MCUs processed since pp_drv_init()        */
	uint32_t busy_clk;      /* accelerator clocks spent (model)          */
	uint32_t wait_polls;    /* FINISH polls that found the engine busy   */
} pp_stats_t;

int  pp_drv_init(void);                                   /* reset + self test, 0 = ok   */
void pp_drv_load(const int32_t coef[PP_BLOCKS][64], const uint8_t mode[PP_BLOCKS]);
void pp_drv_start(void);                                  /* START = 1                  */
int  pp_drv_busy(void);                                   /* 1 while FINISH = 0         */
void pp_drv_wait(void);                                   /* poll FINISH                */
void pp_drv_read(uint16_t px[PP_PIXELS]);                 /* read pixel RAM, START = 0  */
const pp_stats_t *pp_drv_stats(void);

#ifdef __cplusplus
}
#endif
#endif
