/* PC driver for the JPEG stage benchmark.
   usage: jbench <video.mjpeg> <outdir> [reps]
   - checks the stage decoder against jd_decomp() on every frame (bit-exact)
   - prints the per-stage time share (A52 entropy, A53 IDCT, A54 colour, A55 output)
   - writes golden vectors (frame 0) for the VHDL testbenches and frame0.ppm */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "jbench.h"

static uint16_t fb[JB_MAX_W * JB_MAX_H];

static uint8_t *load(const char *fn, size_t *len)
{
	FILE *f = fopen(fn, "rb");
	uint8_t *b;
	if (!f) return NULL;
	fseek(f, 0, SEEK_END); *len = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
	b = (uint8_t *)malloc(*len);
	if (fread(b, 1, *len, f) != *len) { free(b); b = NULL; }
	fclose(f);
	return b;
}

static void write_ppm(const char *fn, const uint16_t *p, int w, int h)
{
	FILE *f = fopen(fn, "wb");
	int i;
	fprintf(f, "P6\n%d %d\n255\n", w, h);
	for (i = 0; i < w * h; i++) {
		uint16_t v = p[i];
		unsigned char rgb[3] = { (unsigned char)((v >> 8) & 0xF8), (unsigned char)((v >> 3) & 0xFC), (unsigned char)((v << 3) & 0xF8) };
		fwrite(rgb, 1, 3, f);
	}
	fclose(f);
}

int main(int argc, char **argv)
{
	size_t len, pos = 0, start, flen;
	uint8_t *buf;
	char path[512];
	FILE *gi, *gc;
	JBenchResult r;
	int reps = argc > 3 ? atoi(argv[3]) : 10, k, rc;
	double tot;

	if (argc < 3) { fprintf(stderr, "usage: jbench <video.mjpeg> <outdir> [reps]\n"); return 2; }
	buf = load(argv[1], &len);
	if (!buf) { fprintf(stderr, "cannot read %s\n", argv[1]); return 1; }

	/* pass 1: correctness on all frames + golden vectors of frame 0 */
	memset(&r, 0, sizeof r);
	snprintf(path, sizeof path, "%s/idct_vectors.txt", argv[2]); gi = fopen(path, "w");
	snprintf(path, sizeof path, "%s/color_vectors.txt", argv[2]); gc = fopen(path, "w");
	k = 0;
	while ((flen = jb_next_frame(buf, len, &pos, &start)) != 0) {
		rc = jb_frame(buf + start, flen, &r, k == 0 ? gi : NULL, k == 0 ? gc : NULL, k == 0 ? fb : NULL);
		if (rc) { printf("frame %d: error %d\n", k, rc); break; }
		k++;
	}
	fclose(gi); fclose(gc);
	snprintf(path, sizeof path, "%s/frame0.ppm", argv[2]);
	write_ppm(path, fb, 240, 240);
	printf("file=%s frames=%u mcus/frame=%u pixel_mismatches=%u error=%d\n",
	       argv[1], r.frames, r.frames ? r.mcus / r.frames : 0, r.mismatches, r.last_error);
	printf("blocks: idct=%u dcfill=%u other=%u (idct share %.1f%%)\n", r.blk_idct, r.blk_dcfill, r.blk_other,
	       100.0 * r.blk_idct / (r.blk_idct + r.blk_dcfill + r.blk_other));

	/* pass 2: timing, reps x all frames */
	memset(&r, 0, sizeof r);
	for (int rep = 0; rep < reps; rep++) {
		pos = 0;
		while ((flen = jb_next_frame(buf, len, &pos, &start)) != 0)
			jb_frame(buf + start, flen, &r, NULL, NULL, NULL);
	}
	tot = (double)(r.t_entropy + r.t_idct + r.t_color + r.t_output);
	printf("ticks/MCU: entropy=%.0f idct=%.0f color=%.0f output=%.0f | stage-sum=%.0f reference=%.0f\n",
	       (double)r.t_entropy / r.mcus, (double)r.t_idct / r.mcus, (double)r.t_color / r.mcus,
	       (double)r.t_output / r.mcus, tot / r.mcus, (double)r.t_reference / r.mcus);
	printf("share: A52 entropy=%.1f%% A53 idct=%.1f%% A54 color=%.1f%% A55 output=%.1f%%\n",
	       100 * r.t_entropy / tot, 100 * r.t_idct / tot, 100 * r.t_color / tot, 100 * r.t_output / tot);
	return r.mismatches ? 1 : 0;
}
