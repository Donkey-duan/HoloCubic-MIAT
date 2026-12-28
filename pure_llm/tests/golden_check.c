/* golden_check.c - checks the CPU/accelerator split of src/jpeg_dec.c against
 * golden/pp_photos.txt: for every MCU of the test photos, the accelerator input produced by the
 * entropy decoder (mode bit + 64 int32 per block) and the 256 output pixels of the pixel
 * pipeline driver must equal the golden vectors.
 * usage: golden_check <golden.txt> <photo1.jpg> ... [--dump out.txt]
 *   --dump also writes the vectors of the given files in the same format (used to make
 *   extra test vectors for the VHDL test bench, e.g. from video frames). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/jpeg_dec.h"
#include "../src/pixpipe.h"

static FILE *s_gold, *s_dump;
static long s_mcus, s_bad;

static long next_num(void)
{
	long v;
	if (fscanf(s_gold, "%ld", &v) != 1) { printf("golden file ended early\n"); exit(1); }
	return v;
}

static void hook(int mx, int my, const int32_t coef[6][64], const uint8_t mode[6], const uint16_t px[256])
{
	int bad = 0;
	if (s_dump) {
		fprintf(s_dump, "%d %d\n", mx, my);
		for (int b = 0; b < 6; b++) {
			fprintf(s_dump, "%d", mode[b]);
			for (int i = 0; i < 64; i++) fprintf(s_dump, " %ld", (long)coef[b][i]);
			fputc('\n', s_dump);
		}
		for (int i = 0; i < 256; i++) fprintf(s_dump, i ? " %u" : "%u", px[i]);
		fputc('\n', s_dump);
	}
	if (!s_gold) { s_mcus++; return; }
	if (next_num() != mx || next_num() != my) bad |= 1;
	for (int b = 0; b < 6; b++) {
		if (next_num() != mode[b]) bad |= 2;
		for (int i = 0; i < 64; i++) if (next_num() != coef[b][i]) bad |= 4;
	}
	for (int i = 0; i < 256; i++) if (next_num() != px[i]) bad |= 8;
	if (bad && s_bad < 10) printf("MCU %ld (%d,%d): mismatch flags %d\n", s_mcus, mx, my, bad);
	s_bad += bad != 0;
	s_mcus++;
}

static int sink(void *c, int x, int y, int w, int h, const uint16_t *p) { (void)c; (void)x; (void)y; (void)w; (void)h; (void)p; return 1; }

int main(int argc, char **argv)
{
	int i, nfiles = 0;
	if (argc < 3) { printf("usage: %s <golden|-> <jpg>... [--dump out]\n", argv[0]); return 2; }
	if (strcmp(argv[1], "-") && !(s_gold = fopen(argv[1], "r"))) { printf("cannot open %s\n", argv[1]); return 2; }
	for (i = 2; i < argc; i++)
		if (!strcmp(argv[i], "--dump") && i + 1 < argc) { s_dump = fopen(argv[i + 1], "w"); argc = i; break; }
	pp_drv_init();
	jpg_set_mcu_hook(hook);
	for (i = 2; i < argc; i++) {
		FILE *f = fopen(argv[i], "rb");
		static uint8_t buf[1 << 20];
		size_t n;
		jpg_mem_t m;
		jres_t r;
		if (!f) { printf("cannot open %s\n", argv[i]); return 2; }
		n = fread(buf, 1, sizeof buf, f);
		fclose(f);
		m.p = buf; m.len = n; m.pos = 0;
		r = jpg_decode(jpg_mem_in, &m, sink, NULL, 240, 240, NULL);
		printf("%s: %s\n", argv[i], jpg_err_str(r));
		nfiles++;
	}
	if (s_gold) {
		long extra;
		if (fscanf(s_gold, "%ld", &extra) == 1) { printf("golden file has more MCUs than decoded\n"); s_bad++; }
	}
	if (s_dump) fclose(s_dump);
	printf("%d files, %ld MCUs, %ld mismatching MCUs -> %s\n", nfiles, s_mcus, s_bad,
	       s_bad ? "FAIL" : "PASS");
	return s_bad ? 1 : 0;
}
