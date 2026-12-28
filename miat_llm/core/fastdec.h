/* fastdec.h - A52, A53 and A54 of the FAST_PATH build: the same coefficients and the same pixels as
 * TJpgDec (jd_stage_*), in fewer cycles.  tests/test_fastdec.c compares every MCU of every film,
 * photo and damaged stream; prof/fastbench.c repeats it on the chip, where fd_color() is fd_color_pie.S.
 *   A52  one bit reader for code and value, kept in registers; the coefficients are cleared only when a block has AC terms
 *   A53  rows and columns that hold no AC term are not transformed
 *   A54  eight pixels at a time, written big-endian straight into the display's strip;
 *        an MCU whose six blocks are flat is four colours and needs no transform at all */
#ifndef FASTDEC_H
#define FASTDEC_H
#include <stdint.h>
#include "../jpeg/tjpgd.h"
#ifdef __cplusplus
extern "C" {
#endif

#define FD_STRIDE 240                               /* pixels per strip row */

typedef struct {
	uint8_t cols[JD_MAXBLK], rows[JD_MAXBLK];   /* bit i: column / row i of the block holds an AC term */
	uint8_t flat;                               /* 1: all six blocks are DC only */
} FdInfo;

int     fd_ok(const JDEC *jd);                      /* 1: 240 wide, 4:2:0, whole MCUs: this path applies */
JRESULT fd_entropy(JSTAGE *st, FdInfo *fi);         /* A52 */
void    fd_idct(JSTAGE *st, const FdInfo *fi, jd_yuv_t *yuv);   /* A53, yuv 16-byte aligned */
void    fd_color(const jd_yuv_t *yuv, uint16_t *dst);           /* A54, dst 16-byte aligned, FD_STRIDE */
void    fd_color_c(const jd_yuv_t *yuv, uint16_t *dst);         /* the same in C (PC, and the reference on the chip) */
void    fd_flat(const JSTAGE *st, uint16_t rgb[4]);             /* A53 + A54 of a flat MCU: its four colours */
void    fd_fill(const uint16_t rgb[4], uint16_t *dst);

#ifdef __cplusplus
}
#endif
#endif
