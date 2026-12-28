/* refdec.c - reference frames for the oracle (R5): TJpgDec R0.03 as configured in
 * upstream/AIO_Firmware_PIO/lib/TJpg_Decoder/src, jd_decomp() at scale 0 into a 240x240 RGB565
 * frame buffer (cleared to 0 before each image, image at the top-left corner), then the platform's
 * frame hash: FNV-1a over the pixels row by row, low byte first (platform/hal_neutral.c).
 * usage: refdec <file.jpg|file.mjpeg>...   prints "<file> <frame index> <hash|ERR code> <w>x<h>" per frame;
 * an MJPEG file is cut at every SOI (FF D8 FF). */
#include "tjpgd.h"           /* first: on _WIN32 it typedefs uint32_t itself (unsigned long) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FB 240
static uint16_t s_fb[FB * FB];

typedef struct { const uint8_t *p; size_t n, pos; } Src;

static size_t in_fn(JDEC *jd, uint8_t *buf, size_t n)
{
	Src *s = (Src *)jd->device;
	if (n > s->n - s->pos) n = s->n - s->pos;
	if (buf) memcpy(buf, s->p + s->pos, n);
	s->pos += n;
	return n;
}

static int out_fn(JDEC *jd, void *bitmap, JRECT *r)
{
	const uint16_t *px = (const uint16_t *)bitmap;
	(void)jd;
	for (unsigned y = r->top; y <= r->bottom; y++)
		for (unsigned x = r->left; x <= r->right; x++, px++)
			if (x < FB && y < FB) s_fb[y * FB + x] = *px;
	return 1;
}

static uint32_t fb_hash(void)
{
	uint32_t h = 2166136261u;
	for (int i = 0; i < FB * FB; i++) {
		h = (h ^ (s_fb[i] & 0xFF)) * 16777619u;
		h = (h ^ (s_fb[i] >> 8)) * 16777619u;
	}
	return h;
}

static void one(const char *name, int k, const uint8_t *p, size_t n)
{
	static uint8_t work[8192];
	JDEC jd;
	Src s = { p, n, 0 };
	JRESULT r;
	memset(s_fb, 0, sizeof s_fb);
	memset(&jd, 0, sizeof jd);
	jd.swap = 0;                     /* upstream's TJpgDec (Bodmer) has a byte-swap flag: native RGB565, R in bits 15..11 */
	r = jd_prepare(&jd, in_fn, work, sizeof work, &s);
	if (r == JDR_OK) r = jd_decomp(&jd, out_fn, 0);
	if (r == JDR_OK) printf("%s %d %08X %ux%u\n", name, k, (unsigned)fb_hash(), jd.width, jd.height);
	else printf("%s %d ERR%d 0x0\n", name, k, (int)r);
}

int main(int argc, char **argv)
{
	for (int a = 1; a < argc; a++) {
		FILE *f = fopen(argv[a], "rb");
		uint8_t *b;
		long n;
		if (!f) { printf("%s 0 ERRopen 0x0\n", argv[a]); continue; }
		fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
		b = (uint8_t *)malloc((size_t)n + 1);
		if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { printf("%s 0 ERRread 0x0\n", argv[a]); fclose(f); free(b); continue; }
		fclose(f);
		long st[4096];
		int m = 0;
		for (long i = 0; i + 2 < n && m < 4096; i++)
			if (b[i] == 0xFF && b[i + 1] == 0xD8 && b[i + 2] == 0xFF) st[m++] = i;
		if (m == 0) printf("%s 0 ERRnosoi 0x0\n", argv[a]);
		for (int k = 0; k < m; k++) one(argv[a], k, b + st[k], (size_t)((k + 1 < m ? st[k + 1] : n) - st[k]));
		free(b);
	}
	return 0;
}
