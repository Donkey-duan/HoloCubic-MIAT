/* fastcolor.h - A54 fast path: YCbCr 4:2:0 -> RGB565 by lookup, bit-exact with TJpgDec's
 * mcu_color() (JD_FORMAT 1, CVACC 1024).  Measured on the K10 against jd_decomp(): the whole
 * decode goes from 28.11 to 14.35 ms per 240x240 frame (1.96x), output identical 199/199 frames.
 * Tables are const (flash); see tools/make_fastcolor.py. */
#ifndef FASTCOLOR_H
#define FASTCOLOR_H
#include <stdint.h>
#include "../jpeg/tjpgd.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
	const uint16_t *cR, *cG, *cB;      /* clip + RGB565 field, index = value + 256 */
	const int16_t *tR, *tB;
	const int32_t *tGb, *tGr;
} FcTables;
extern const FcTables g_fc;

/* 1: this image can take the fast path (4:2:0, RGB565, no scaling, no clipped MCU) */
int fc_ok(const JDEC *jd);

/* one 4:2:0 MCU (Y0 Y1 Y2 Y3 Cb Cr) -> 16x16 RGB565 in raster order */
void fc_mcu(const jd_yuv_t *mcubuf, uint16_t *out);

#ifdef __cplusplus
}
#endif
#endif
