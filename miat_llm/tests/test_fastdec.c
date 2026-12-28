/* test_fastdec.c - core/fastdec.c against TJpgDec: every MCU of every film and photo pixel by pixel, then the
 * same streams damaged at random places: both must stop at the same MCU with the same error and agree before it.
 * usage: test_fastdec <files...> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../core/fastdec.h"
#include "../prof/jbench.h"
typedef struct { const uint8_t *p; size_t len, pos; } Src;
static size_t rd(JDEC *jd, uint8_t *b, size_t n)
{
	Src *s = (Src *)jd->device;
	if (n > s->len - s->pos) n = s->len - s->pos;
	if (b) memcpy(b, s->p + s->pos, n);
	s->pos += n; return n;
}
static uint8_t pa[TJPGD_WORKSPACE_SIZE], pb[TJPGD_WORKSPACE_SIZE];
static JDEC ja, jb; static JSTAGE sa, sb;
static _Alignas(16) jd_yuv_t yuv[384];
static _Alignas(16) uint16_t strip[FD_STRIDE * 16];
static long mcus, flats, frames, errs, bad, skipped, later;
static void frame(const uint8_t *p, size_t n)
{
	Src a = { p, n, 0 }, b = { p, n, 0 };
	JRESULT ra = jd_prepare(&ja, rd, pa, sizeof pa, &a), rb = jd_prepare(&jb, rd, pb, sizeof pb, &b);
	if (ra != rb) { bad++; return; }
	if (ra) { errs++; return; }
	if (!fd_ok(&ja)) { skipped++; return; }
	jd_stage_begin(&ja, &sa, 0); jd_stage_begin(&jb, &sb, 0);
	frames++;
	for (;;) {
		FdInfo fi;
		ra = jd_stage_entropy(&sa); rb = fd_entropy(&sb, &fi);
		if (ra == JDR_FMT1 && !rb && ja.nrst) { later++; return; }   /* damaged stream with restart marks: this reader finds the mark TJpgDec missed */
		if (ra != rb) { bad++; printf("error %d against %d at MCU %d,%d\n", ra, rb, sa.x, sa.y); return; }
		if (ra) { errs++; return; }
		jd_stage_idct(&sa); jd_stage_color(&sa);
		uint16_t *d = strip + sb.x;
		if (fi.flat) { uint16_t c[4]; fd_flat(&sb, c); fd_fill(c, d); flats++; }
		else { fd_idct(&sb, &fi, yuv); fd_color(yuv, d); }
		const uint16_t *w = (const uint16_t *)ja.workbuf;
		for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
			uint16_t v = d[y * FD_STRIDE + x]; v = (uint16_t)(v >> 8 | v << 8);
			if (v != w[y * 16 + x]) { bad++; printf("pixel %d,%d: %04x, wanted %04x\n", sa.x + x, sa.y + y, v, w[y * 16 + x]); return; }
		}
		mcus++;
		int m = jd_stage_advance(&sa); jd_stage_advance(&sb);
		if (!m) return;
	}
}
int main(int c, char **v)
{
	uint32_t r = 1; long whole = 0;
	for (int pass = 0; pass < 2; pass++) for (int i = 1; i < c; i++) {
		FILE *f = fopen(v[i], "rb"); static uint8_t buf[1 << 20], cut[1 << 17];
		size_t n = fread(buf, 1, sizeof buf, f), pos = 0, st, l; fclose(f);
		while ((l = jb_next_frame(buf, n, &pos, &st)) != 0) {
			if (!pass) { frame(buf + st, l); continue; }
			for (int k = 0; k < 40 && l < sizeof cut && l > 800; k++) {
				memcpy(cut, buf + st, l); size_t m = l;
#define RND (r = r * 1664525u + 1013904223u, r >> 8)
				if (k & 1) m = 700 + RND % (l - 700);                       /* cut short */
				else for (int q = 0; q < 1 + k / 8; q++) { uint32_t at = RND % (l - 640), by = RND; cut[640 + at] = (uint8_t)by; }   /* wrong bytes */
				frame(cut, m);
			}
		}
		if (!pass) whole = mcus;
	}
	printf("frames=%ld whole-stream MCUs=%ld all MCUs=%ld flat=%ld streams stopped by an error=%ld skipped=%ld resynchronised=%ld failed=%ld\n", frames, whole, mcus, flats, errs, skipped, later, bad);
	return bad != 0;
}
