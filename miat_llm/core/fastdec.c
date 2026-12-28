/* fastdec.c - see fastdec.h */
#include <string.h>
#include "fastdec.h"
#if JD_FASTDECODE != 2 || JD_FORMAT != 1
#error "FAST_PATH needs JD_FASTDECODE=2 and RGB565"
#endif
#if defined(ESP_PLATFORM) && !defined(FD_IN_FLASH)
#include "esp_attr.h"
#define FD_HOT IRAM_ATTR
#else
#define FD_HOT
#endif
#define HUFF_BIT JD_HUFF_BIT                        /* as in tjpgd.c */

static const uint8_t k_zig[64] = {
	 0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
	35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

int fd_ok(const JDEC *jd)
{
	return jd->msx == 2 && jd->msy == 2 && jd->ncomp == 3 && jd->scale == 0 && jd->swap == 0 &&
	       jd->width == FD_STRIDE && (jd->height & 15) == 0;
}

/* ------------------------------------------------------------- A52 */
/* The reader keeps 24 to 31 bits in w (n of them valid), or fewer when the input is over; a marker is held
 * back and one-bits follow it, as in TJpgDec.  w, n and the input pointer stay in registers for a whole MCU. */
static uint8_t *more_input(JDEC *jd, uint8_t **end)       /* the next buffer, or NULL when the input is over */
{
	size_t got = jd->infunc(jd, jd->inbuf, JD_SZBUF);
	*end = jd->inbuf + got;
	return got ? jd->inbuf : NULL;
}

#define REFILL() \
	while (n <= 23) { \
		unsigned by = 0xFF; \
		if (!marker) { \
			if (dp == de) { if (over || !(dp = more_input(jd, &de))) { over = 1; dp = de; break; } } \
			by = *dp++; \
			if (by == 0xFF) { \
				if (dp == de) { if (over || !(dp = more_input(jd, &de))) { over = 1; dp = de; break; } } \
				marker = *dp++; \
			} \
		} \
		w = w << 8 | by; n += 8; \
	}
#define PEEK(k) ((w >> (n - (k))) & ((1u << (k)) - 1))

/* codes longer than HUFF_BIT: length << 8 | value, or a negative error */
static int long_code(const JDEC *jd, uint32_t w, unsigned n, unsigned id, unsigned cls)
{
	const uint8_t *hb = jd->huffbits[id][cls] + HUFF_BIT, *hd = jd->huffdata[id][cls] + jd->longofs[id][cls];
	const uint16_t *hc = jd->huffcode[id][cls] + jd->longofs[id][cls];
	w &= (1UL << n) - 1;
	for (unsigned bl = HUFF_BIT + 1; bl <= 16; bl++) {
		unsigned nc = *hb++, d = w >> (n - bl);
		for (; nc; nc--, hd++) if (d == *hc++) return (int)(bl << 8 | *hd);
	}
	return -(int)JDR_FMT1;
}

FD_HOT JRESULT fd_entropy(JSTAGE *st, FdInfo *fi)
{
	JDEC *jd = st->jd;
	uint32_t w = jd->wreg;
	unsigned n = jd->dbit, any = 0, over = 0, marker = jd->marker;
	uint8_t *dp = jd->dptr, *de = jd->dptr + jd->dctr;
	if (jd->nrst && st->rst++ == jd->nrst) {            /* restart mark: as TJpgDec's restart() */
		unsigned m = marker, want = 0xD0u | (st->rsc++ & 7);
		if (!m) for (unsigned i = 0; i < 2; i++) {
			if (dp == de && !(dp = more_input(jd, &de))) return JDR_INP;
			m = m << 8 | *dp++;
			if (i == 1) { if (m >> 8 != 0xFF) return JDR_FMT1; m &= 0xFF; }
		}
		marker = 0;
		if (m != want) return JDR_FMT1;
		n = 0; w = 0;
		jd->dcv[0] = jd->dcv[1] = jd->dcv[2] = 0;
		st->rst = 1;
	}
	for (unsigned blk = 0; blk < 6; blk++) {
		unsigned cmp = blk < 4 ? 0 : blk - 3, id = cmp ? 1 : 0, z = 1, cols = 0, rows = 0, clean = 0;
		const int32_t *dqf = jd->qttbl[jd->qtid[cmp]];
		const uint16_t *lut = jd->hufflut_ac[id];
		int32_t *t = st->coef[blk];
		int d, e;
		unsigned s;
		REFILL()
		if (n < 16) return JDR_INP;
		d = jd->hufflut_dc[id][PEEK(HUFF_BIT)];
		if (d != 0xFF) { n -= (unsigned)d >> 4; s = (unsigned)d & 15; }
		else {
			if ((d = long_code(jd, w, n, id, 0)) < 0) return (JRESULT)-d;
			n -= (unsigned)d >> 8; s = (unsigned)d & 0xFF;
		}
		d = jd->dcv[cmp];
		if (s) {
			if (n < s) { REFILL() if (n < s) return JDR_INP; }
			e = (int)PEEK(s); n -= s;
			if (!(e >> (s - 1))) e -= (1 << s) - 1;
			d += e;
			jd->dcv[cmp] = (int16_t)d;
		}
		t[0] = d * dqf[0] >> 8;
		do {
			REFILL()
			if (n < 16) return JDR_INP;
			d = lut[PEEK(HUFF_BIT)];
			if (d == 0xFFFF && (d = long_code(jd, w, n, id, 1)) < 0) return (JRESULT)-d;
			n -= (unsigned)d >> 8;
			d &= 0xFF;
			if (d == 0) break;
			z += (unsigned)d >> 4;
			if (z >= 64) return JDR_FMT1;
			if (!clean) { memset(&t[1], 0, 63 * sizeof t[0]); clean = 1; }
			s = (unsigned)d & 15;
			if (s) {
				unsigned i = k_zig[z];
				if (n < s) { REFILL() if (n < s) return JDR_INP; }
				e = (int)PEEK(s); n -= s;
				if (!(e >> (s - 1))) e -= (1 << s) - 1;
				t[i] = e * dqf[i] >> 8;
				cols |= 1u << (i & 7); rows |= 1u << (i >> 3);
			}
		} while (++z < 64);
		st->mode[blk] = z == 1 ? JD_BLK_DCFILL : JD_BLK_IDCT;
		fi->cols[blk] = (uint8_t)cols;
		fi->rows[blk] = (uint8_t)rows;
		any |= z != 1;
	}
	jd->wreg = w; jd->dbit = (uint8_t)n; jd->marker = (uint8_t)marker; jd->dptr = dp; jd->dctr = (size_t)(de - dp);
	fi->flat = !any;
	return JDR_OK;
}

/* ------------------------------------------------------------- A53 */
#define M13 5792                                    /* TJpgDec's constants: 1.41421, 1.08239, 2.61313, 1.84776 x 4096 */
#define M2  4433
#define M4  10703
#define M5  7568

/* one 8-point transform of TJpgDec's block_idct(); s2..s7 given as 0 disappear at compile time */
#define IDCT8(s0, s1, s2, s3, s4, s5, s6, s7) \
	int32_t v0 = (s0), v1 = (s2), v2 = (s4), v3 = (s6), v4, v5, v6, v7, t10, t11, t12, t13; \
	t10 = v0 + v2; t12 = v0 - v2; t11 = (v1 - v3) * M13 >> 12; v3 += v1; t11 -= v3; \
	v0 = t10 + v3; v3 = t10 - v3; v1 = t11 + t12; v2 = t12 - t11; \
	v4 = (s7); v5 = (s1); v6 = (s5); v7 = (s3); \
	t10 = v5 - v4; t11 = v5 + v4; t12 = v6 - v7; v7 += v6; \
	v5 = (t11 - v7) * M13 >> 12; v7 += t11; t13 = (t10 + t12) * M5 >> 12; \
	v4 = t13 - (t10 * M2 >> 12); v6 = t13 - (t12 * M4 >> 12) - v7; v5 -= v6; v4 -= v5;

FD_HOT static void block(int32_t *s, jd_yuv_t *o, unsigned cols, unsigned rows)
{
	unsigned i;
	for (i = 0; i < 8; i++) {
		int32_t *p = s + i;
		if (!(cols >> i & 1)) {                         /* no AC term in this column: eight times its first value */
			int32_t v = p[0];
			if (v || i == 0) p[8] = p[16] = p[24] = p[32] = p[40] = p[48] = p[56] = v;
			continue;
		}
#define BACK8 p[0] = v0 + v7; p[56] = v0 - v7; p[8] = v1 + v6; p[48] = v1 - v6; \
	p[16] = v2 + v5; p[40] = v2 - v5; p[24] = v3 + v4; p[32] = v3 - v4;
		if (rows & 0xF0) { IDCT8(p[0], p[8], p[16], p[24], p[32], p[40], p[48], p[56]) BACK8 }
		else { IDCT8(p[0], p[8], p[16], p[24], 0, 0, 0, 0) BACK8 }          /* AC terms in rows 0 to 3 only */
	}
#define OUT8 \
	o[0] = (jd_yuv_t)((v0 + v7) >> 8); o[7] = (jd_yuv_t)((v0 - v7) >> 8); o[1] = (jd_yuv_t)((v1 + v6) >> 8); o[6] = (jd_yuv_t)((v1 - v6) >> 8); \
	o[2] = (jd_yuv_t)((v2 + v5) >> 8); o[5] = (jd_yuv_t)((v2 - v5) >> 8); o[3] = (jd_yuv_t)((v3 + v4) >> 8); o[4] = (jd_yuv_t)((v3 - v4) >> 8);
	if (!(cols & 0xFE)) {                               /* only column 0: every row is one value */
		for (i = 0; i < 8; i++, s += 8, o += 8) {
			jd_yuv_t v = (jd_yuv_t)((s[0] + (128 << 8)) >> 8);
			o[0] = o[1] = o[2] = o[3] = o[4] = o[5] = o[6] = o[7] = v;
		}
	} else if (!(cols & 0xF0)) {                        /* columns 0 to 3 */
		for (i = 0; i < 8; i++, s += 8, o += 8) { IDCT8(s[0] + (128 << 8), s[1], s[2], s[3], 0, 0, 0, 0) OUT8 }
	} else {
		for (i = 0; i < 8; i++, s += 8, o += 8) { IDCT8(s[0] + (128 << 8), s[1], s[2], s[3], s[4], s[5], s[6], s[7]) OUT8 }
	}
}

FD_HOT void fd_idct(JSTAGE *st, const FdInfo *fi, jd_yuv_t *yuv)
{
	for (unsigned k = 0; k < 6; k++, yuv += 64) {
		if (st->mode[k] == JD_BLK_DCFILL) {
			uint32_t v = (uint16_t)(jd_yuv_t)(st->coef[k][0] / 256 + 128), *p = (uint32_t *)(void *)yuv;
			v |= v << 16;
			for (unsigned i = 0; i < 32; i += 4) { p[i] = v; p[i + 1] = v; p[i + 2] = v; p[i + 3] = v; }
		} else block(st->coef[k], yuv, fi->cols[k], fi->rows[k]);
	}
}

/* ------------------------------------------------------------- A54 */
static inline int clip8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static inline uint16_t pix(int y, int cb, int cr)   /* mcu_color() of TJpgDec, then the panel's byte order */
{
	int r = clip8(y + 1435 * cr / 1024), g = clip8(y - (352 * cb + 731 * cr) / 1024), b = clip8(y + 1814 * cb / 1024);
	uint16_t v = (uint16_t)((r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3);
	return (uint16_t)(v >> 8 | v << 8);
}

void fd_color_c(const jd_yuv_t *m, uint16_t *dst)
{
	for (unsigned y = 0; y < 16; y++, dst += FD_STRIDE)
		for (unsigned x = 0; x < 16; x++) {
			unsigned c = 256 + (y >> 1) * 8 + (x >> 1);
			dst[x] = pix(m[(y >> 3) * 128 + (x >> 3) * 64 + (y & 7) * 8 + (x & 7)], m[c] - 128, m[c + 64] - 128);
		}
}

#ifndef FD_PIE
void fd_color(const jd_yuv_t *yuv, uint16_t *dst) { fd_color_c(yuv, dst); }
#endif

FD_HOT void fd_flat(const JSTAGE *st, uint16_t rgb[4])
{
	int cb = (jd_yuv_t)(st->coef[4][0] / 256 + 128) - 128, cr = (jd_yuv_t)(st->coef[5][0] / 256 + 128) - 128;
	for (unsigned k = 0; k < 4; k++) rgb[k] = pix((jd_yuv_t)(st->coef[k][0] / 256 + 128), cb, cr);
}

FD_HOT void fd_fill(const uint16_t rgb[4], uint16_t *dst)
{
	for (unsigned h = 0; h < 4; h += 2) {
		uint32_t a = rgb[h] | (uint32_t)rgb[h] << 16, b = rgb[h + 1] | (uint32_t)rgb[h + 1] << 16;
		for (unsigned y = 0; y < 8; y++, dst += FD_STRIDE) {
			uint32_t *p = (uint32_t *)(void *)dst;
			p[0] = a; p[1] = a; p[2] = a; p[3] = a; p[4] = b; p[5] = b; p[6] = b; p[7] = b;
		}
	}
}

#ifdef FD_PIE
#define V8(v) v, v, v, v, v, v, v, v
static const int16_t k_pie[] __attribute__((aligned(16))) = {
	V8(128), V8(1435), V8(-1435), V8(1814), V8(-1814), V8(352), V8(731), V8(-352), V8(-731),
	V8(255), V8(0xF8), V8(0xFC), V8(2048), V8(64), V8(1) };
void fd_color_pie(const int16_t *yuv, uint16_t *dst, const int16_t *k, int16_t *tmp);
FD_HOT void fd_color(const jd_yuv_t *yuv, uint16_t *dst)
{
	static int16_t tmp[48] __attribute__((aligned(16)));
	fd_color_pie(yuv, dst, k_pie, tmp);
}
#endif
