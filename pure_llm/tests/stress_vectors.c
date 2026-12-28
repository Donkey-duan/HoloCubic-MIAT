/* stress_vectors.c - extra accelerator test vectors with an independent reference.
 *
 * Includes the reference tjpgd.c itself to call its static block_idct() and mcu_output(), so the
 * expected pixels come straight from TJpgDec (not from src/pixpipe.c). The MCUs are random,
 * with realistic, large and full-range int32 coefficients (int32 wrap-around in the IDCT,
 * int16 truncation, clipping of the colour conversion) and random mode bits.
 * The mode-1 DC fill is the expression of TJpgDec mcu_load(): (jd_yuv_t)((*tmp / 256) + 128).
 * usage: stress_vectors <out.txt> <count> [seed]
 * also checks src/pixpipe.c (the C model used by the driver) against the same reference. */
#include "tjpgd.c"
#include <stdio.h>
#include <stdlib.h>
#include "../src/pixpipe.h"

static uint16_t s_px[256];
static int out_cb(JDEC *jd, void *bmp, JRECT *r)
{
	(void)jd; (void)r;
	memcpy(s_px, bmp, sizeof s_px);
	return 1;
}

static uint32_t s_rng = 1;
static uint32_t rnd(void) { s_rng ^= s_rng << 13; s_rng ^= s_rng >> 17; s_rng ^= s_rng << 5; return s_rng; }

static int32_t rcoef(int cls)
{
	switch (cls) {
	case 0: return (int32_t)(rnd() % 6001) - 3000;                 /* realistic            */
	case 1: return (int32_t)(rnd() % 2000001) - 1000000;           /* large                */
	default: { int32_t v = (int32_t)rnd(); return v == INT32_MIN ? 0 : v; }   /* any int32 */
	}
}

int main(int argc, char **argv)
{
	static uint8_t work[1024] __attribute__((aligned(4)));
	static jd_yuv_t mcubuf[6 * 64];
	FILE *f;
	int count, n, b, i, model_bad = 0;
	JDEC jd;
	if (argc < 3) { printf("usage: %s out.txt count [seed]\n", argv[0]); return 2; }
	f = fopen(argv[1], "w");
	count = atoi(argv[2]);
	if (argc > 3) s_rng = (uint32_t)atoi(argv[3]) | 1;
	memset(&jd, 0, sizeof jd);
	jd.msx = jd.msy = 2; jd.ncomp = 3; jd.width = jd.height = 16; jd.scale = 0;
	jd.workbuf = work; jd.mcubuf = mcubuf;
	pp_drv_init();
	for (n = 0; n < count; n++) {
		int32_t coef[6][64], tmp[64];
		uint8_t mode[6];
		uint16_t model[256];
		int cls = n < count / 3 ? 0 : (n < 2 * count / 3 ? 1 : 2);
		for (b = 0; b < 6; b++) {
			int sparse = (int)(rnd() % 4);                          /* 0: dense, else few terms */
			mode[b] = (uint8_t)(rnd() % 5 == 0);
			for (i = 0; i < 64; i++)
				coef[b][i] = (mode[b] && i) ? 0 : ((sparse && i > (int)(rnd() % 12)) ? 0 : rcoef(cls));
			if (mode[b]) {
				jd_yuv_t d = (jd_yuv_t)((coef[b][0] / 256) + 128);   /* mcu_load() DC fill */
				for (i = 0; i < 64; i++) mcubuf[b * 64 + i] = d;
			} else {
				memcpy(tmp, coef[b], sizeof tmp);
				block_idct(tmp, &mcubuf[b * 64]);
			}
		}
		mcu_output(&jd, out_cb, 0, 0);
		/* the C model of the driver must agree with the reference too */
		pp_drv_load((const int32_t(*)[64])coef, mode);
		pp_drv_start(); pp_drv_wait(); pp_drv_read(model);
		if (memcmp(model, s_px, sizeof model)) model_bad++;
		fprintf(f, "%d %d\n", (n % 15) * 16, (n / 15 % 15) * 16);
		for (b = 0; b < 6; b++) {
			fprintf(f, "%d", mode[b]);
			for (i = 0; i < 64; i++) fprintf(f, " %ld", (long)coef[b][i]);
			fputc('\n', f);
		}
		for (i = 0; i < 256; i++) fprintf(f, i ? " %u" : "%u", s_px[i]);
		fputc('\n', f);
	}
	fclose(f);
	printf("stress vectors: %d MCUs written to %s; C model vs TJpgDec: %d mismatching MCUs -> %s\n",
	       count, argv[1], model_bad, model_bad ? "FAIL" : "PASS");
	return model_bad ? 1 : 0;
}
