/* ref_compare.c - bit-exactness test of src/jpeg_dec.c against the reference TJpgDec R0.03
 * (upstream/.../tjpgd.c compiled unchanged, same configuration and 3500-byte pool).
 *
 * usage: ref_compare <sd_root> [mutations] [seed]
 *   1. every .jpg of /image and /system (menu cards)
 *   2. every frame of every .mjpeg of /movie (split at EOI)
 *   3. 'mutations' corrupted copies (byte changes, truncation, missing EOI, inserted markers)
 *   For each input: result code and the whole 240x240 frame buffer must be equal, for both
 *   reconstruction paths of jpeg_dec.c (pixel pipeline driver and CPU).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <stdint.h>
#pragma push_macro("_WIN32")
#undef _WIN32                      /* tjpgd.h would typedef its own int types on Windows */
#include "tjpgd.h"
#pragma pop_macro("_WIN32")
#include "../src/jpeg_dec.h"
#include "../src/pixpipe.h"

#define W 240
#define H 240

static uint16_t fb_ref[W * H], fb_dut[W * H];

/* ------------------------------------------------------------------ reference */
typedef struct { const uint8_t *p; size_t len, pos; } msrc_t;
static msrc_t s_ref_src;
static size_t ref_in(JDEC *jd, uint8_t *buf, size_t n)       /* as TJpg_Decoder::jd_input */
{
	(void)jd;
	if (s_ref_src.pos + n > s_ref_src.len) n = s_ref_src.len - s_ref_src.pos;
	if (buf) memcpy(buf, s_ref_src.p + s_ref_src.pos, n);
	s_ref_src.pos += n;
	return n;
}
static int ref_out(JDEC *jd, void *bmp, JRECT *r)
{
	uint16_t *px = (uint16_t *)bmp;
	int w = r->right + 1 - r->left;
	(void)jd;
	for (int y = r->top; y <= r->bottom; y++)
		for (int x = r->left; x <= r->right; x++, px++)
			if (x < W && y < H) fb_ref[y * W + x] = *px;
			else (void)0;
	(void)w;
	return 1;
}
static int ref_decode(const uint8_t *p, size_t len, int *w, int *h)
{
	static uint8_t pool[3500] __attribute__((aligned(4)));
	JDEC jd;
	JRESULT r;
	memset(&jd, 0, sizeof jd);
	s_ref_src.p = p; s_ref_src.len = len; s_ref_src.pos = 0;
	r = jd_prepare(&jd, ref_in, pool, sizeof pool, NULL);
	*w = *h = 0;
	if (r != JDR_OK) return r;
	*w = jd.width; *h = jd.height;
	if (jd.width > W || jd.height > H) return 100;             /* not compared */
	return jd_decomp(&jd, ref_out, 0);
}

/* ------------------------------------------------------------------ device under test */
static int dut_out(void *ctx, int x, int y, int w, int h, const uint16_t *px)
{
	(void)ctx;
	for (int r = 0; r < h; r++)
		for (int c = 0; c < w; c++)
			if (x + c < W && y + r < H) fb_dut[(y + r) * W + x + c] = px[r * w + c];
	return 1;
}
static int dut_decode(const uint8_t *p, size_t len)
{
	jpg_mem_t m = { p, len, 0 };
	jpg_info_t info;
	return jpg_decode(jpg_mem_in, &m, dut_out, NULL, W, H, &info);
}

/* ------------------------------------------------------------------ compare */
static long s_cases, s_fail, s_ok_images, s_err_images;
static int s_trace, s_only;       /* debugging: only=1 runs the reference only, 2 the DUT only */

static int check(const char *name, const uint8_t *p, size_t len, int verbose)
{
	int w, h, rr, rd, path, bad = 0;
	int trace = s_trace;
	if (trace) fprintf(stderr, "case %s ref\n", name);
	memset(fb_ref, 0x55, sizeof fb_ref);
	if (s_only == 2) { dut_decode(p, len); return 0; }
	rr = ref_decode(p, len, &w, &h);
	if (s_only == 1) return 0;
	if (trace) fprintf(stderr, "  ref=%d\n", rr);
	if (rr == 100) return 0;                                    /* > 240x240: refused by design */
	for (path = 0; path < 2; path++) {
		jpg_force_cpu(path);
		memset(fb_dut, 0x55, sizeof fb_dut);
		rd = dut_decode(p, len);
		if (trace) fprintf(stderr, "  dut[%d]=%d\n", path, rd);
		if (rd != rr || memcmp(fb_ref, fb_dut, sizeof fb_ref) != 0) {
			int diff = 0;
			for (int i = 0; i < W * H; i++) diff += fb_ref[i] != fb_dut[i];
			printf("MISMATCH %s path=%s ref=%d dut=%d pixels_diff=%d\n", name,
			       path ? "cpu" : "pixpipe", rr, rd, diff);
			bad = 1;
		}
	}
	jpg_force_cpu(0);
	s_cases++;
	if (bad) s_fail++;
	if (rr == 0) s_ok_images++; else s_err_images++;
	if (verbose && !bad) printf("ok  %-40s %dx%d result=%d\n", name, w, h, rr);
	return bad;
}

static uint8_t *load(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	uint8_t *b;
	long n;
	if (!f) return NULL;
	fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
	b = malloc((size_t)n + 1);
	*len = fread(b, 1, (size_t)n, f);
	fclose(f);
	return b;
}

static uint32_t s_rng = 1;
static uint32_t rnd(void) { s_rng = s_rng * 1664525u + 1013904223u; return s_rng >> 8; }

static void mutate_and_check(const char *name, const uint8_t *p, size_t len, int count)
{
	uint8_t *b = malloc(len + 16);
	char nm[160];
	for (int k = 0; k < count; k++) {
		size_t n = len;
		int kind = (int)(rnd() % 6);
		memcpy(b, p, len);
		if (len < 800 && (kind == 4 || kind == 5)) kind = 0;   /* scan offsets need a long file */
		switch (kind) {
		case 0: { int c = 1 + rnd() % 4; while (c--) b[rnd() % n] = (uint8_t)rnd(); } break;  /* random bytes */
		case 1: n = 2 + rnd() % (len - 2); break;                                          /* truncation   */
		case 2: n = len - 2; break;                                                         /* no EOI       */
		case 3: { size_t i = 2 + rnd() % 600; if (i < n) b[i] = (uint8_t)rnd(); } break;  /* header byte  */
		case 4: { size_t i = 700 + rnd() % (len - 702); b[i] = 0xFF; b[i + 1] = (uint8_t)(0xD0 + rnd() % 16); } break; /* marker in scan */
		case 5: { size_t i = 700 + rnd() % (len - 702); b[i] ^= (uint8_t)(1u << (rnd() % 8)); } break; /* one bit flip */
		}
		snprintf(nm, sizeof nm, "%s#mut%d(kind %d)", name, k, kind);
		check(nm, b, n, 0);
	}
	free(b);
}

static int list(const char *dir, const char *ext, char names[][256], int max)
{
	DIR *d = opendir(dir);
	struct dirent *e;
	int n = 0;
	if (!d) return 0;
	while ((e = readdir(d)) && n < max) {
		size_t l = strlen(e->d_name), el = strlen(ext);
		if (l > el && !strcmp(e->d_name + l - el, ext)) snprintf(names[n++], 256, "%s/%s", dir, e->d_name);
	}
	closedir(d);
	return n;
}

/* FNV-1a of the 240x240 frame buffer, as hal_neutral.c logs it */
static uint32_t fnv(const uint16_t *fb)
{
	uint32_t h = 2166136261u;
	for (int i = 0; i < W * H; i++) {
		h = (h ^ (fb[i] & 0xFF)) * 16777619u;
		h = (h ^ (fb[i] >> 8)) * 16777619u;
	}
	return h;
}

/* --hash <file>...: reference (TJpgDec) frame hash of each JPEG, or of each frame of a
 * .mjpeg (frames split at EOI); the screen starts black and keeps the previous frame */
static int hash_mode(int argc, char **argv)
{
	memset(fb_ref, 0, sizeof fb_ref);
	for (int i = 2; i < argc; i++) {
		size_t len, k, s = 0;
		int w, h;
		uint8_t *b = load(argv[i], &len);
		if (!b) { printf("%s ERROR\n", argv[i]); continue; }
		if (strstr(argv[i], ".mjpeg")) {
			for (k = 0; k + 1 < len; k++) {
				if (b[k] == 0xFF && b[k + 1] == 0xD8) s = k;
				if (b[k] == 0xFF && b[k + 1] == 0xD9) {
					ref_decode(b + s, k + 2 - s, &w, &h);
					printf("%s %08X\n", argv[i], (unsigned)fnv(fb_ref));
				}
			}
		} else {
			int r = ref_decode(b, len, &w, &h);
			printf("%s %08X %d\n", argv[i], (unsigned)fnv(fb_ref), r);
		}
		free(b);
	}
	return 0;
}

int main(int argc, char **argv)
{
	static char names[64][256];
	if (argc > 1 && !strcmp(argv[1], "--hash")) return hash_mode(argc, argv);
	char dir[400];
	const char *root = argc > 1 ? argv[1] : "data/sd";
	int muts = argc > 2 ? atoi(argv[2]) : 300, n, i;
	size_t len;
	uint8_t *b;
	s_rng = argc > 3 ? (uint32_t)atoi(argv[3]) : 1;
	s_trace = argc > 4 && !strcmp(argv[4], "trace");
	s_only = argc > 4 ? (!strcmp(argv[4], "ref") ? 1 : !strcmp(argv[4], "dut") ? 2 : 0) : 0;
	setvbuf(stdout, NULL, _IONBF, 0);
	if (pp_drv_init() != 0) { printf("pixpipe self test FAILED\n"); return 1; }

	printf("== images and menu cards\n");
	snprintf(dir, sizeof dir, "%s/image", root);
	n = list(dir, ".jpg", names, 32);
	snprintf(dir, sizeof dir, "%s/system", root);
	n += list(dir, ".jpg", names + n, 32);
	for (i = 0; i < n; i++) {
		if (!(b = load(names[i], &len))) continue;
		check(names[i], b, len, 1);
		mutate_and_check(names[i], b, len, muts);
		free(b);
	}
	printf("== movie frames\n");
	snprintf(dir, sizeof dir, "%s/movie", root);
	n = list(dir, ".mjpeg", names, 32);
	for (i = 0; i < n; i++) {
		size_t s = 0, frames = 0, k;
		if (!(b = load(names[i], &len))) continue;
		for (k = 0; k + 1 < len; k++) {
			if (b[k] == 0xFF && b[k + 1] == 0xD8) s = k;
			if (b[k] == 0xFF && b[k + 1] == 0xD9) {
				char nm[400];
				snprintf(nm, sizeof nm, "%s[%zu]", names[i], frames);
				check(nm, b + s, k + 2 - s, 0);
				if (frames % 20 == 0) mutate_and_check(nm, b + s, k + 2 - s, muts / 10 + 1);
				frames++;
			}
		}
		printf("ok  %-40s %zu frames compared\n", names[i], frames);
		free(b);
	}
	printf("== summary: %ld inputs (%ld decoded fully, %ld stopped with an error), %ld mismatches\n",
	       s_cases, s_ok_images, s_err_images, s_fail);
	printf("pixpipe: %u MCUs, %u accelerator clocks\n", (unsigned)pp_drv_stats()->mcus,
	       (unsigned)pp_drv_stats()->busy_clk);
	return s_fail ? 1 : 0;
}
