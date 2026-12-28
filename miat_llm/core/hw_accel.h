/* hw_accel.h - driver of the pixel-reconstruction accelerator (A53 + A54 in hardware).
 *
 * Register view (identical to vhdl/pixpipe_top.vhd):
 *   COEF RAM : 6 blocks x 64 x int32   de-quantized coefficients (raster order)
 *   MODE     : 6 x {0 = IDCT, 1 = DC fill}, NBLK = 6 (H2V2 / 4:2:0 MCU only)
 *   START    : level input  (held high while the GRAFCET step 53 is active)
 *   FINISH   : level output (high after the MCU is done, until START falls)
 *   PIX RAM  : 256 x uint16 RGB565, raster order of the 16x16 MCU
 *
 * Two back-ends share this API:
 *   - hw_accel.c : bit-exact behavioural model (used on PC and on the ESP32-S3,
 *                  which has no FPGA fabric); it also reports the clock count the
 *                  VHDL needs, so the system-level speed-up can be estimated.
 *   - GHDL       : vhdl/tb_pixpipe.vhd replays the same MCUs from vector files and
 *                  checks every output word (co-simulation through files).
 */
#ifndef HW_ACCEL_H
#define HW_ACCEL_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PP_NBLK 6
#define PP_NPIX 256

void hw_pp_load(const int32_t coef[PP_NBLK][64], const uint8_t mode[PP_NBLK]);
void hw_pp_start(int level);         /* drive START                            */
int  hw_pp_finish(void);             /* sample FINISH (advances the model)     */
const uint16_t *hw_pp_pixels(void);  /* PIX RAM                                */
uint32_t hw_pp_clocks_last(void);    /* accelerator clocks used by the last MCU */
uint64_t hw_pp_clocks_total(void);

/* bit-exact reference of the colour stage for one H2V2 MCU (also used by tests) */
void pp_color_ref(const int16_t mcubuf[PP_NBLK * 64], uint16_t out[PP_NPIX], int swap);

#ifdef __cplusplus
}
#endif
#endif
