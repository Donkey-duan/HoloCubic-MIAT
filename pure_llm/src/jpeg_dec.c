/* jpeg_dec.c - baseline JPEG decoder (see jpeg_dec.h).
 *
 * Re-implementation from the behaviour of TJpgDec R0.03 as configured in the HoloCubic firmware
 * (upstream/AIO_Firmware_PIO/lib/TJpg_Decoder). Everything that changes the output pixels or the
 * point where decoding stops on bad data follows the reference:
 *   - SOI search, segment parsing order and its error codes, 512-byte segment limit,
 *   - the 3500-byte work pool accounting (files needing more tables fail like the reference),
 *   - the 32-bit bit reader of JD_FASTDECODE 1 (markers inside the scan produce 1-bits),
 *   - incremental Huffman search, DC prediction stored as int16, restart intervals,
 *   - de-quantisation "coef * (q * Ipsf) >> 8", DC-only blocks filled without IDCT,
 *   - MCU clipping at the right / bottom edge.
 * All storage is static: no heap, no PSRAM.
 */
#include <string.h>
#include "jpeg_dec.h"
#include "pixpipe.h"

#define SZBUF        512                /* stream input buffer and segment limit (JD_SZBUF) */
#define POOL_SIZE    3500               /* TJPGD_WORKSPACE_SIZE for JD_FASTDECODE 1          */
#define HT_MAX       496                /* code words per Huffman table (512-byte segment)  */

static const uint8_t Zig[64] = {
	 0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
	12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
	35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
	58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

/* Arai input scale factors, Q13, truncated exactly like the reference table */
#define S(v) ((uint16_t)((v) * 8192))
static const uint16_t Ipsf[64] = {
	S(1.00000), S(1.38704), S(1.30656), S(1.17588), S(1.00000), S(0.78570), S(0.54120), S(0.27590),
	S(1.38704), S(1.92388), S(1.81226), S(1.63099), S(1.38704), S(1.08979), S(0.75066), S(0.38268),
	S(1.30656), S(1.81226), S(1.70711), S(1.53636), S(1.30656), S(1.02656), S(0.70711), S(0.36048),
	S(1.17588), S(1.63099), S(1.53636), S(1.38268), S(1.17588), S(0.92388), S(0.63638), S(0.32442),
	S(1.00000), S(1.38704), S(1.30656), S(1.17588), S(1.00000), S(0.78570), S(0.54120), S(0.27590),
	S(0.78570), S(1.08979), S(1.02656), S(0.92388), S(0.78570), S(0.61732), S(0.42522), S(0.21677),
	S(0.54120), S(0.75066), S(0.70711), S(0.63638), S(0.54120), S(0.42522), S(0.29290), S(0.14932),
	S(0.27590), S(0.38268), S(0.36048), S(0.32442), S(0.27590), S(0.21678), S(0.14932), S(0.07612)
};
#undef S

typedef struct {
	/* input */
	jpg_in_fn in; void *in_ctx;
	uint8_t  inbuf[SZBUF];
	size_t   dctr;                      /* bytes left in inbuf  */
	uint8_t *dptr;                      /* next byte in inbuf   */
	uint8_t  seg[SZBUF];                /* segment buffer       */
	/* bit reader */
	uint32_t wreg;
	unsigned dbit;
	uint8_t  marker;
	/* tables */
	int      pool;                      /* bytes left in the emulated work pool */
	uint8_t  hbits[2][2][16];
	uint16_t hcode[2][2][HT_MAX];
	uint8_t  hdata[2][2][HT_MAX];
	uint8_t  hok[2][2];
	int32_t  qt[4][64];
	uint8_t  qok[4];
	/* frame */
	uint16_t width, height, nrst;
	uint8_t  ncomp, msx, msy, qtid[3];
	int16_t  dcv[3];
	/* MCU */
	int32_t  coef[6][64];               /* entropy decoder output (accelerator input) */
	uint8_t  mode[6];                   /* 1 = DC only                                */
	int16_t  smp[6][64];                /* CPU reconstruction path                    */
	uint16_t px[256];                   /* RGB565 MCU                                 */
	uint16_t crop[256];
} jdec_t;

static jdec_t J;                        /* one decoder instance, statically allocated */
static jpg_mcu_hook_fn s_hook;
static int s_force_cpu;

void jpg_set_mcu_hook(jpg_mcu_hook_fn fn) { s_hook = fn; }
void jpg_force_cpu(int on) { s_force_cpu = on; }

size_t jpg_mem_in(void *ctx, uint8_t *buf, size_t n)
{
	jpg_mem_t *m = (jpg_mem_t *)ctx;
	if (m->pos + n > m->len) n = m->len - m->pos;
	if (buf) memcpy(buf, m->p + m->pos, n);
	m->pos += n;
	return n;
}

const char *jpg_err_str(jres_t r)
{
	static const char *const s[] = { "ok", "interrupted", "input ended", "pool full",
		"segment too long", "parameter", "corrupt data", "unsupported format",
		"unsupported standard", "image too large" };
	return (unsigned)r <= JR_SIZE ? s[r] : "?";
}

static int pool_alloc(jdec_t *jd, size_t n)          /* 1 = ok */
{
	n = (n + 3) & ~(size_t)3;
	if ((size_t)jd->pool < n) return 0;
	jd->pool -= (int)n;
	return 1;
}

static uint16_t be16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }

/* ----------------------------------------------------------------------- tables */
static jres_t make_qt(jdec_t *jd, const uint8_t *d, size_t n)
{
	while (n) {
		unsigned id, i;
		if (n < 65) return JR_FMT1;
		n -= 65;
		if (*d & 0xF0) return JR_FMT1;            /* 16-bit tables are not supported */
		id = *d++ & 3;
		if (!pool_alloc(jd, 64 * 4)) return JR_MEM1;
		jd->qok[id] = 1;
		for (i = 0; i < 64; i++) {
			unsigned zi = Zig[i];
			jd->qt[id][zi] = (int32_t)((uint32_t)*d++ * Ipsf[zi]);
		}
	}
	return JR_OK;
}

static jres_t make_ht(jdec_t *jd, const uint8_t *d, size_t n)
{
	while (n) {
		unsigned cls, num, i, j, b;
		size_t np = 0;
		uint16_t hc = 0;
		if (n < 17) return JR_FMT1;
		n -= 17;
		if (*d & 0xEE) return JR_FMT1;            /* class 0/1, table 0/1 only */
		cls = *d >> 4; num = *d & 0x0F; d++;
		if (!pool_alloc(jd, 16)) return JR_MEM1;
		for (i = 0; i < 16; i++) np += (jd->hbits[num][cls][i] = *d++);
		if (!pool_alloc(jd, np * 2)) return JR_MEM1;
		if (np > HT_MAX) return JR_FMT1;          /* cannot happen with a 512-byte segment */
		for (j = i = 0; i < 16; i++) {            /* canonical code words */
			for (b = jd->hbits[num][cls][i]; b; b--) jd->hcode[num][cls][j++] = hc++;
			hc <<= 1;
		}
		if (n < np) return JR_FMT1;
		n -= np;
		if (!pool_alloc(jd, np)) return JR_MEM1;
		jd->hok[num][cls] = 1;
		for (i = 0; i < np; i++) {
			uint8_t v = *d++;
			if (!cls && v > 11) return JR_FMT1;
			jd->hdata[num][cls][i] = v;
		}
	}
	return JR_OK;
}

/* ----------------------------------------------------------------------- bit reader */
/* fills the working register up to 'need' bits; 0 = ok, else error code */
static jres_t fill(jdec_t *jd, unsigned need, unsigned *pwbit, uint32_t *pw)
{
	unsigned wbit = *pwbit, d, flg = 0;
	uint32_t w = *pw;
	while (wbit < need) {
		if (jd->marker) {
			d = 0xFF;                             /* stalled at a marker: stuff 1-bits */
		} else {
			if (!jd->dctr) {
				jd->dptr = jd->inbuf;
				jd->dctr = jd->in(jd->in_ctx, jd->inbuf, SZBUF);
				if (!jd->dctr) return JR_INP;
			}
			d = *jd->dptr++; jd->dctr--;
			if (flg) {
				flg = 0;
				if (d != 0) jd->marker = (uint8_t)d;   /* a marker, not a stuffed 0xFF */
				d = 0xFF;
			} else if (d == 0xFF) {
				flg = 1;
				continue;
			}
		}
		w = w << 8 | d;
		wbit += 8;
	}
	*pwbit = wbit; *pw = w;
	return JR_OK;
}

static int huff(jdec_t *jd, unsigned id, unsigned cls)   /* >= 0 symbol, < 0 -error */
{
	unsigned wbit = jd->dbit % 32, bl, nc;
	uint32_t w = jd->wreg & ((1UL << wbit) - 1);
	const uint8_t *hb = jd->hbits[id][cls], *hd = jd->hdata[id][cls];
	const uint16_t *hc = jd->hcode[id][cls];
	jres_t r = fill(jd, 16, &wbit, &w);
	if (r) return -(int)r;
	jd->wreg = w;
	for (bl = 1; bl <= 16; bl++) {
		nc = *hb++;
		if (nc) {
			unsigned d = (unsigned)(w >> (wbit - bl));
			do {
				if (d == *hc++) { jd->dbit = wbit - bl; return *hd; }
				hd++;
			} while (--nc);
		}
	}
	return -(int)JR_FMT1;
}

static int bits(jdec_t *jd, unsigned nbit)               /* >= 0 value, < 0 -error */
{
	unsigned wbit = jd->dbit % 32;
	uint32_t w = jd->wreg & ((1UL << wbit) - 1);
	jres_t r = fill(jd, nbit, &wbit, &w);
	if (r) return -(int)r;
	jd->wreg = w;
	jd->dbit = wbit - nbit;
	return (int)(w >> ((wbit - nbit) % 32));
}

static jres_t restart(jdec_t *jd, uint16_t rstn)
{
	uint16_t m = 0;
	if (jd->marker) {
		m = (uint16_t)(0xFF00 | jd->marker);
		jd->marker = 0;
	} else {
		for (int i = 0; i < 2; i++) {
			if (!jd->dctr) {
				jd->dptr = jd->inbuf;
				jd->dctr = jd->in(jd->in_ctx, jd->inbuf, SZBUF);
				if (!jd->dctr) return JR_INP;
			}
			m = (uint16_t)(m << 8 | *jd->dptr++);
			jd->dctr--;
		}
	}
	if ((m & 0xFFD8) != 0xFFD0 || (m & 7) != (rstn & 7)) return JR_FMT1;
	jd->dbit = 0;
	jd->dcv[0] = jd->dcv[1] = jd->dcv[2] = 0;
	return JR_OK;
}

/* ----------------------------------------------------------------------- MCU */
/* entropy decoding of one MCU into coef[][] / mode[] (blocks: nby Y, then Cb, Cr) */
static jres_t mcu_entropy(jdec_t *jd)
{
	unsigned nby = jd->msx * jd->msy, blk;
	for (blk = 0; blk < nby + 2; blk++) {
		unsigned cmp = blk < nby ? 0 : blk - nby + 1, id, z, bc, i;
		int32_t *tmp = jd->coef[blk];
		const int32_t *dqf;
		int d, e;
		if (cmp && jd->ncomp != 3) { jd->mode[blk] = 2; continue; }   /* grey image: no chroma */
		id = cmp ? 1 : 0;
		d = huff(jd, id, 0);                       /* DC: size category */
		if (d < 0) return (jres_t)(-d);
		bc = (unsigned)d;
		d = jd->dcv[cmp];
		if (bc) {
			e = bits(jd, bc);
			if (e < 0) return (jres_t)(-e);
			bc = 1u << (bc - 1);
			if (!(e & (int)bc)) e -= (int)(bc << 1) - 1;
			d += e;
			jd->dcv[cmp] = (int16_t)d;
		}
		dqf = jd->qt[jd->qtid[cmp]];
		tmp[0] = (int32_t)((uint32_t)d * (uint32_t)dqf[0]) >> 8;
		memset(&tmp[1], 0, 63 * sizeof(int32_t));
		z = 1;
		do {                                       /* AC: (run, size) symbols */
			d = huff(jd, id, 1);
			if (d == 0) break;                     /* EOB */
			if (d < 0) return (jres_t)(-d);
			bc = (unsigned)d;
			z += bc >> 4;
			if (z >= 64) return JR_FMT1;
			if (bc &= 0x0F) {
				d = bits(jd, bc);
				if (d < 0) return (jres_t)(-d);
				bc = 1u << (bc - 1);
				if (!(d & (int)bc)) d -= (int)(bc << 1) - 1;
				i = Zig[z];
				tmp[i] = (int32_t)((uint32_t)d * (uint32_t)dqf[i]) >> 8;
			}
		} while (++z < 64);
		jd->mode[blk] = (uint8_t)(z == 1);         /* no AC term: DC fill, no IDCT */
	}
	return JR_OK;
}

/* CPU reconstruction of a generic MCU (any supported sampling) into px[] (mx*my pixels) */
static void mcu_cpu_pixels(jdec_t *jd)
{
	unsigned nby = jd->msx * jd->msy, blk, mx = jd->msx * 8u, my = jd->msy * 8u, ix, iy;
	uint16_t *o = jd->px;
	for (blk = 0; blk < nby + 2; blk++) {
		if (jd->mode[blk] == 2) { for (int i = 0; i < 64; i++) jd->smp[blk][i] = 128; }
		else if (jd->mode[blk] == 1) pp_dc_fill(jd->coef[blk][0], jd->smp[blk]);
		else pp_idct_block(jd->coef[blk], jd->smp[blk]);
	}
	for (iy = 0; iy < my; iy++) {
		const int16_t *base = &jd->smp[0][0], *py, *pc;
		py = pc = base;
		if (my == 16) { pc += 64 * 4 + (iy >> 1) * 8; if (iy >= 8) py += 64; }
		else pc += mx * 8 + iy * 8;
		py += iy * 8;
		for (ix = 0; ix < mx; ix++) {
			int cb = pc[0], cr = pc[64];
			if (mx == 16) { if (ix == 8) py += 64 - 8; pc += ix & 1; }
			else pc++;
			*o++ = pp_ycc_to_565(*py++, cb, cr);
		}
	}
}

/* sends px[] (mx wide) clipped to rx*ry at (x,y) */
static int mcu_emit(jdec_t *jd, jpg_out_fn out, void *octx, unsigned x, unsigned y)
{
	unsigned mx = jd->msx * 8u, my = jd->msy * 8u;
	unsigned rx = (x + mx <= jd->width) ? mx : jd->width - x;
	unsigned ry = (y + my <= jd->height) ? my : jd->height - y;
	const uint16_t *p = jd->px;
	if (rx < mx) {
		for (unsigned r = 0; r < ry; r++) memcpy(&jd->crop[r * rx], &jd->px[r * mx], rx * 2);
		p = jd->crop;
	}
	return out(octx, (int)x, (int)y, (int)rx, (int)ry, p);
}

/* ----------------------------------------------------------------------- header */
static size_t rd(jdec_t *jd, uint8_t *b, size_t n) { return jd->in(jd->in_ctx, b, n); }

static jres_t prepare(jdec_t *jd)
{
	uint8_t *seg = jd->seg;
	uint16_t marker = 0;
	size_t len;
	unsigned i;
	jres_t rc;

	if (!pool_alloc(jd, SZBUF)) return JR_MEM1;           /* stream buffer */
	do {                                                   /* find SOI */
		if (rd(jd, seg, 1) != 1) return JR_INP;
		marker = (uint16_t)(marker << 8 | seg[0]);
	} while (marker != 0xFFD8);

	for (;;) {
		if (rd(jd, seg, 4) != 4) return JR_INP;
		marker = be16(seg);
		len = be16(seg + 2);
		if (len <= 2 || (marker >> 8) != 0xFF) return JR_FMT1;
		len -= 2;
		switch (marker & 0xFF) {
		case 0xC0:                                         /* SOF0 baseline */
			if (len > SZBUF) return JR_MEM2;
			if (rd(jd, seg, len) != len) return JR_INP;
			jd->width = be16(&seg[3]);
			jd->height = be16(&seg[1]);
			jd->ncomp = seg[5];
			if (jd->ncomp != 3 && jd->ncomp != 1) return JR_FMT3;
			for (i = 0; i < jd->ncomp; i++) {
				uint8_t b = seg[7 + 3 * i];
				if (i == 0) {
					if (b != 0x11 && b != 0x22 && b != 0x21) return JR_FMT3;
					jd->msx = b >> 4; jd->msy = b & 15;
				} else if (b != 0x11) return JR_FMT3;
				jd->qtid[i] = seg[8 + 3 * i];
				if (jd->qtid[i] > 3) return JR_FMT3;
			}
			break;
		case 0xDD:                                         /* DRI */
			if (len > SZBUF) return JR_MEM2;
			if (rd(jd, seg, len) != len) return JR_INP;
			jd->nrst = be16(seg);
			break;
		case 0xC4:                                         /* DHT */
			if (len > SZBUF) return JR_MEM2;
			if (rd(jd, seg, len) != len) return JR_INP;
			if ((rc = make_ht(jd, seg, len)) != JR_OK) return rc;
			break;
		case 0xDB:                                         /* DQT */
			if (len > SZBUF) return JR_MEM2;
			if (rd(jd, seg, len) != len) return JR_INP;
			if ((rc = make_qt(jd, seg, len)) != JR_OK) return rc;
			break;
		case 0xDA: {                                       /* SOS */
			unsigned n;
			size_t wl;
			if (len > SZBUF) return JR_MEM2;
			if (rd(jd, seg, len) != len) return JR_INP;
			if (!jd->width || !jd->height) return JR_FMT1;
			if (seg[0] != jd->ncomp) return JR_FMT3;
			for (i = 0; i < jd->ncomp; i++) {
				uint8_t b = seg[2 + 2 * i];
				unsigned c = i ? 1 : 0;
				if (b != 0x00 && b != 0x11) return JR_FMT3;
				if (!jd->hok[c][0] || !jd->hok[c][1]) return JR_FMT1;
				if (!jd->qok[jd->qtid[i]]) return JR_FMT1;
			}
			n = (unsigned)jd->msy * jd->msx;
			if (!n) return JR_FMT1;
			wl = n * 64 * 2 + 64;
			if (wl < 256) wl = 256;
			if (!pool_alloc(jd, wl)) return JR_MEM1;
			if (!pool_alloc(jd, (n + 2) * 64 * 2)) return JR_MEM1;
			return JR_OK;
		}
		case 0xC1: case 0xC2: case 0xC3: case 0xC5: case 0xC6: case 0xC7:
		case 0xC9: case 0xCA: case 0xCB: case 0xCD: case 0xCE: case 0xCF:
		case 0xD9:
			return JR_FMT3;                                /* progressive etc., or EOI */
		default:                                           /* APPn, COM, ...: skip */
			if (rd(jd, NULL, len) != len) return JR_INP;
		}
	}
}

/* ----------------------------------------------------------------------- decode */
jres_t jpg_decode(jpg_in_fn in, void *in_ctx, jpg_out_fn out, void *out_ctx,
                  int max_w, int max_h, jpg_info_t *info)
{
	jdec_t *jd = &J;
	unsigned x, y, mx, my, px_x = 0, px_y = 0;
	uint16_t rst = 0, rsc = 0;
	int hw, pending = 0;
	jres_t rc;

	memset(jd, 0, offsetof(jdec_t, coef));
	jd->in = in; jd->in_ctx = in_ctx;
	jd->pool = POOL_SIZE;
	if (info) memset(info, 0, sizeof *info);

	rc = prepare(jd);
	if (rc != JR_OK) return rc;
	if (info) { info->width = jd->width; info->height = jd->height; info->ncomp = jd->ncomp;
	            info->msx = jd->msx; info->msy = jd->msy; }
	if (jd->width > max_w || jd->height > max_h) return JR_SIZE;

	/* 4:2:0 colour MCUs go to the pixel pipeline, the rest is reconstructed by the CPU */
	hw = jd->msx == 2 && jd->msy == 2 && jd->ncomp == 3 && !s_force_cpu;
	mx = jd->msx * 8u; my = jd->msy * 8u;
	jd->dcv[0] = jd->dcv[1] = jd->dcv[2] = 0;

	for (y = 0; y < jd->height; y += my) {
		for (x = 0; x < jd->width; x += mx) {
			if (jd->nrst && rst++ == jd->nrst) {
				rc = restart(jd, rsc++);
				rst = 1;
			}
			if (rc == JR_OK) rc = mcu_entropy(jd);        /* CPU: MCU n+1 ...            */
			if (hw) {
				if (rc == JR_OK) pp_drv_load((const int32_t(*)[64])jd->coef, jd->mode); /* other bank */
				if (pending) {                            /* ... while the pipeline did n */
					pp_drv_wait();
					pp_drv_read(jd->px);
					pending = 0;
					if (!mcu_emit(jd, out, out_ctx, px_x, px_y)) return JR_INTR;
				}
				if (rc != JR_OK) return rc;
				pp_drv_start();
				pending = 1; px_x = x; px_y = y;
				if (s_hook) {                             /* tests only: synchronous look */
					pp_drv_wait();
					pp_drv_read(jd->px);
					s_hook((int)x, (int)y,(const int32_t(*)[64])jd->coef, jd->mode, jd->px);
					pending = 0;
					if (!mcu_emit(jd, out, out_ctx, x, y)) return JR_INTR;
				}
				if (info) info->mcus_hw++;
			} else {
				if (rc != JR_OK) return rc;
				mcu_cpu_pixels(jd);
				if (info) info->mcus_cpu++;
				if (!mcu_emit(jd, out, out_ctx, x, y)) return JR_INTR;
			}
		}
	}
	if (pending) {
		pp_drv_wait();
		pp_drv_read(jd->px);
		if (!mcu_emit(jd, out, out_ctx, px_x, px_y)) return JR_INTR;
	}
	return JR_OK;
}
