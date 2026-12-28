/* PC driver for the pipeline benchmark: bit-exactness of every variant against jd_decomp().
   usage: pbench <file.jpg|file.mjpeg> ...   (on the PC the "2 cores" variants run inline) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pbench.h"
#include "jbench.h"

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

int main(int argc, char **argv)
{
	PBenchResult r;
	int i, v, bad = 0;
	memset(&r, 0, sizeof r);
	pb_init();
	for (i = 1; i < argc; i++) {
		size_t len, pos = 0, st, n;
		uint8_t *b = load(argv[i], &len);
		if (!b) { fprintf(stderr, "cannot read %s\n", argv[i]); return 1; }
		while ((n = jb_next_frame(b, len, &pos, &st)) != 0) pb_frame(b + st, n, &r);
		free(b);
	}
	printf("frames=%u mcus=%u errors=%u\n", r.frames, r.mcus, r.errors);
	for (v = 0; v < PV_N; v++) {
		printf("%-26s hash_ok=%u/%u ticks/MCU=%.0f\n", pb_variant_name[v], r.hash_ok[v], r.frames,
		       r.mcus ? (double)r.cyc[v] / r.mcus : 0.0);
		if (r.hash_ok[v] != r.frames) bad = 1;
	}
	printf("BIT-EXACT: %s\n", bad || r.errors ? "FAIL" : "PASS");
	return bad;
}
