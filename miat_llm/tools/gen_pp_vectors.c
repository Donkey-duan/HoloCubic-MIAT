/* gen_pp_vectors.c - test vectors for the pixel-reconstruction accelerator.
 * For every MCU of the first <frames> JPEG frames of <file> (still JPEG or MJPEG),
 * writes the accelerator input (6 x {mode, 64 de-quantized coefficients}) and the
 * expected output (256 RGB565 pixels from the software decoder, swap = 0):
 *     mx my
 *     mode c0 c1 ... c63          (6 lines, Y0 Y1 Y2 Y3 Cb Cr)
 *     p0 p1 ... p255              (decimal RGB565, raster order of the 16x16 MCU)
 * usage: gen_pp_vectors <file> <out.txt> <frames> [max_mcus_per_frame]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../jpeg/tjpgd.h"

typedef struct { const uint8_t *p; size_t len, pos; } MemSrc;
static size_t in_mem(JDEC *jd, uint8_t *buf, size_t n)
{
	MemSrc *s = (MemSrc *)jd->device;
	if (n > s->len - s->pos) n = s->len - s->pos;
	if (buf) memcpy(buf, s->p + s->pos, n);
	s->pos += n;
	return n;
}

int main(int argc, char **argv)
{
	static uint8_t pool[TJPGD_WORKSPACE_SIZE];
	FILE *f, *o;
	uint8_t *buf;
	long len, pos = 0, a, b;
	int frames, maxm, fr = 0, m, blk, i, nm = 0, nidct = 0, ndc = 0;
	long nz = 0;
	JDEC jd;
	JSTAGE st;
	MemSrc src;
	if (argc < 4) { fprintf(stderr, "usage: gen_pp_vectors <file> <out> <frames> [max_mcus]\n"); return 2; }
	frames = atoi(argv[3]);
	maxm = argc > 4 ? atoi(argv[4]) : 1 << 30;
	f = fopen(argv[1], "rb");
	if (!f) return 1;
	fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
	buf = malloc((size_t)len);
	if (fread(buf, 1, (size_t)len, f) != (size_t)len) return 1;
	fclose(f);
	o = fopen(argv[2], "w");
	while (fr < frames) {
		for (a = pos; a + 1 < len && !(buf[a] == 0xFF && buf[a + 1] == 0xD8); a++) ;
		for (b = a + 2; b + 1 < len && !(buf[b] == 0xFF && buf[b + 1] == 0xD9); b++) ;
		if (b + 1 >= len) break;
		pos = b + 2;
		src.p = buf + a; src.len = (size_t)(pos - a); src.pos = 0;
		jd.swap = 0;
		if (jd_prepare(&jd, in_mem, pool, sizeof pool, &src) != JDR_OK || jd.msx != 2 || jd.msy != 2 || jd.ncomp != 3) {
			fprintf(stderr, "frame %d: not a baseline 4:2:0 colour JPEG, skipped\n", fr);
			fr++;
			continue;
		}
		jd_stage_begin(&jd, &st, 0);
		m = 0;
		do {
			if (jd_stage_entropy(&st) != JDR_OK) { fprintf(stderr, "stream error\n"); return 1; }
			if (m < maxm) {
				fprintf(o, "%d %d\n", st.x, st.y);
				for (blk = 0; blk < 6; blk++) {
					fprintf(o, "%d", st.mode[blk]);
					for (i = 0; i < 64; i++) { fprintf(o, " %ld", (long)st.coef[blk][i]); nz += st.coef[blk][i] != 0; }
					fprintf(o, "\n");
					if (st.mode[blk] == JD_BLK_IDCT) nidct++; else ndc++;
				}
			}
			jd_stage_idct(&st);
			jd_stage_color(&st);
			if (m < maxm) {
				const uint16_t *px = (const uint16_t *)jd.workbuf;
				for (i = 0; i < 256; i++) fprintf(o, i ? " %u" : "%u", px[i]);
				fprintf(o, "\n");
				nm++;
			}
			m++;
		} while (jd_stage_advance(&st));
		fr++;
	}
	fclose(o);
	printf("%s: frames=%d mcus=%d idct_blocks=%d dc_blocks=%d nonzero_coef_per_block=%.2f\n", argv[1], fr, nm,
	       nidct, ndc, (nidct + ndc) ? (double)nz / (nidct + ndc) : 0.0);
	free(buf);
	return 0;
}
