/* jpeg_dec.h - baseline JPEG decoder, output bit-exact with TJpgDec R0.03 jd_decomp()
 * (configuration of the HoloCubic firmware: JD_FORMAT 1 RGB565, JD_FASTDECODE 1, scale 1/1,
 * no byte swap, 3500-byte work pool).
 *
 * The decoder is split as the hardware/software partition of the project:
 *   CPU      : marker parsing, Huffman (entropy) decoding, de-quantisation   (this file)
 *   pixpipe  : inverse DCT + YCbCr->RGB565 for 4:2:0 MCUs                     (pixpipe.c / VHDL)
 * MCU n is reconstructed by the pixel pipeline while the CPU entropy-decodes MCU n+1.
 * Other samplings (4:4:4, 4:2:2, grey) are reconstructed by the CPU with the same kernels.
 */
#ifndef JPEG_DEC_H
#define JPEG_DEC_H
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {            /* same numbering as TJpgDec JRESULT, plus JR_SIZE */
	JR_OK = 0,            /* succeeded                                     */
	JR_INTR,              /* interrupted by the output function            */
	JR_INP,               /* input stream ended / read error               */
	JR_MEM1,              /* work pool exhausted (TJpgDec 3500-byte pool)  */
	JR_MEM2,              /* segment larger than the 512-byte segment buffer */
	JR_PAR,               /* parameter error                               */
	JR_FMT1,              /* data format error (corrupt data)              */
	JR_FMT2,              /* right format but not supported                */
	JR_FMT3,              /* not supported JPEG standard                   */
	JR_SIZE               /* image larger than the display (240x240)       */
} jres_t;

/* input: copy up to n bytes into buf (buf == NULL: skip them); returns the count, 0 = end */
typedef size_t (*jpg_in_fn)(void *ctx, uint8_t *buf, size_t n);
/* output: one rectangle of RGB565 pixels (w*h, row by row); return 0 to stop decoding */
typedef int (*jpg_out_fn)(void *ctx, int x, int y, int w, int h, const uint16_t *px);

typedef struct {
	uint16_t width, height;
	uint8_t  ncomp, msx, msy;
	uint32_t mcus_hw;        /* MCUs reconstructed by the pixel pipeline */
	uint32_t mcus_cpu;       /* MCUs reconstructed by the CPU path       */
} jpg_info_t;

/* decodes one image; max_w / max_h: larger images are refused with JR_SIZE before any output */
jres_t jpg_decode(jpg_in_fn in, void *in_ctx, jpg_out_fn out, void *out_ctx,
                  int max_w, int max_h, jpg_info_t *info);

/* memory source helper */
typedef struct { const uint8_t *p; size_t len, pos; } jpg_mem_t;
size_t jpg_mem_in(void *ctx, uint8_t *buf, size_t n);

/* debug hook (tests): called for every 4:2:0 MCU (mx, my: pixel position of the MCU)
 * with the accelerator input and output */
typedef void (*jpg_mcu_hook_fn)(int mx, int my, const int32_t coef[6][64], const uint8_t mode[6],
                                const uint16_t px[256]);
void jpg_set_mcu_hook(jpg_mcu_hook_fn fn);
/* tests: force the CPU reconstruction path for every MCU */
void jpg_force_cpu(int on);

const char *jpg_err_str(jres_t r);

#ifdef __cplusplus
}
#endif
#endif
