/* fastcolor.c - see fastcolor.h.  Same loop shape as TJpgDec's mcu_color() so the two can be
 * read side by side: the difference is that every clip, shift and multiply per pixel becomes
 * three table reads and two ORs. */
#include "fastcolor.h"

int fc_ok(const JDEC *jd)
{
	return JD_FORMAT == 1 && jd->msx == 2 && jd->msy == 2 && jd->ncomp == 3 && jd->scale == 0 &&
	       jd->swap == 0 && (jd->width & 15) == 0 && (jd->height & 15) == 0;
}

#ifdef JD_IRAM
#include "esp_attr.h"
#define FC_HOT IRAM_ATTR
#else
#define FC_HOT
#endif

FC_HOT void fc_mcu(const jd_yuv_t *m, uint16_t *out)
{
	unsigned iy, cx;
	for (iy = 0; iy < 16; iy += 2) {
		const jd_yuv_t *y0 = m + ((iy >> 3) << 7) + (iy & 7) * 8, *y1 = y0 + 8;
		const jd_yuv_t *c = m + 256 + (iy >> 1) * 8;
		uint16_t *o0 = out + iy * 16, *o1 = o0 + 16;
		for (cx = 0; cx < 8; cx++) {
			int cb, cr, a, b, d, e;
			const uint16_t *pr, *pg, *pb;
			if (cx == 4) { y0 += 64 - 8; y1 += 64 - 8; }
			cb = c[cx]; cr = c[cx + 64];
			pr = g_fc.cR + 256 + g_fc.tR[cr];
			pg = g_fc.cG + 256 - (g_fc.tGb[cb] + g_fc.tGr[cr]) / 1024;
			pb = g_fc.cB + 256 + g_fc.tB[cb];
			a = y0[0]; b = y0[1]; d = y1[0]; e = y1[1];
			y0 += 2; y1 += 2;
			o0[0] = pr[a] | pg[a] | pb[a]; o0[1] = pr[b] | pg[b] | pb[b];
			o1[0] = pr[d] | pg[d] | pb[d]; o1[1] = pr[e] | pg[e] | pb[e];
			o0 += 2; o1 += 2;
		}
	}
}
