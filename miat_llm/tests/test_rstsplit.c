/* test_rstsplit.c - one frame decoded by two workers, split at its restart intervals.
 *
 * A JPEG scan is sequential only inside a restart interval: at an RSTn marker the DC predictors
 * are reset and the bit stream is byte aligned.  With one restart per MCU row a 240x240 frame
 * has 15 self-contained segments, so the entropy stage - which is otherwise strictly serial and
 * is the largest stage left after the colour table - can be split between the two cores.
 * This test proves the split is exact on the PC before it is taken to the board: the two halves
 * must reconstruct the frame the single sequential decode produces, pixel for pixel.
 *
 * usage: build/test_rstsplit.exe data/sd_rst/image/photo1.jpg   -> last line "failed=0" */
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

static int fails;
static void check(const char *name, int ok, const char *info)
{
	printf("%s %s%s%s\n", ok ? "PASS" : "FAIL", name, ok ? "" : "  ", ok ? "" : info);
	fails += !ok;
}

/* byte offset of the first entropy byte after each RSTn marker; seg 0 needs no entry */
static int rst_offsets(const uint8_t *d, size_t len, size_t *off, int max)
{
	size_t i;
	int n = 0;
	for (i = 0; i + 1 < len && n < max; i++)
		if (d[i] == 0xFF && d[i + 1] >= 0xD0 && d[i + 1] <= 0xD7) { off[n++] = i + 2; i++; }
	return n;
}

static uint16_t fb_ref[240 * 240], fb_split[240 * 240];
static uint8_t pool_a[TJPGD_WORKSPACE_SIZE] __attribute__((aligned(4)));
static uint8_t pool_b[TJPGD_WORKSPACE_SIZE] __attribute__((aligned(4)));

static void blit(uint16_t *fb, const JSTAGE *st, const uint16_t *px)
{
	int w = st->rect.right - st->rect.left + 1, h = st->rect.bottom - st->rect.top + 1, j, i;
	for (j = 0; j < h; j++)
		for (i = 0; i < w; i++)
			if (st->rect.left + i < 240 && st->rect.top + j < 240)
				fb[(st->rect.top + j) * 240 + st->rect.left + i] = px[j * w + i];
}

/* decode `mcus` MCUs starting at restart segment `seg`; seg 0 with mcus < 0 means the whole frame */
static JRESULT decode_part(const uint8_t *d, size_t len, uint8_t *pool, size_t poolsz,
                           size_t start_off, unsigned seg, long mcus, uint16_t *fb, unsigned *done)
{
	JDEC jd;
	JSTAGE st;
	MemSrc src;
	JRESULT rc;
	long n = 0;

	src.p = d; src.len = len; src.pos = 0;
	jd.swap = 0;
	rc = jd_prepare(&jd, in_mem, pool, poolsz, &src);
	if (rc != JDR_OK) return rc;
	if (seg == 0) {
		rc = jd_stage_begin(&jd, &st, 0);   /* jd_prepare already left the stream at the scan */
	} else {
		src.pos = start_off;                    /* the worker's own view of the stream */
		rc = jd_stage_seek(&jd, &st, 0, seg);
	}
	if (rc != JDR_OK) return rc;
	do {
		rc = jd_stage_entropy(&st);
		if (rc != JDR_OK) return rc;
		jd_stage_idct(&st);
		rc = jd_stage_color(&st);
		if (rc != JDR_OK) return rc;
		if (!st.empty) blit(fb, &st, (const uint16_t *)jd.workbuf);
		n++;
		if (mcus >= 0 && n >= mcus) break;
	} while (jd_stage_advance(&st));
	*done = (unsigned)n;
	return JDR_OK;
}

int main(int argc, char **argv)
{
	const char *path = argc > 1 ? argv[1] : "data/sd_rst/image/photo1.jpg";
	static uint8_t buf[200000];
	size_t off[64], len;
	unsigned n1 = 0, n2 = 0, nref = 0;
	char info[128];
	FILE *f = fopen(path, "rb");
	int nrst, half, per_seg, i, diff = 0;

	if (!f) { printf("FAIL cannot open %s\n", path); return 2; }
	len = fread(buf, 1, sizeof buf, f);
	fclose(f);
	nrst = rst_offsets(buf, len, off, 64);
	snprintf(info, sizeof info, "found %d", nrst);
	check("the film carries restart markers", nrst > 1, info);
	if (nrst < 2) { printf("failed=%d\n", fails); return 1; }

	/* reference: one worker, the whole frame */
	if (decode_part(buf, len, pool_a, sizeof pool_a, 0, 0, -1, fb_ref, &nref) != JDR_OK) {
		printf("FAIL reference decode\nfailed=%d\n", fails + 1);
		return 1;
	}
	per_seg = (int)(nref / (unsigned)(nrst + 1));
	snprintf(info, sizeof info, "%u MCUs over %d segments", nref, nrst + 1);
	check("the reference decoded the whole frame", nref > 0 && per_seg > 0, info);

	/* two workers: segments [0, half) and [half, nrst+1) */
	memset(fb_split, 0, sizeof fb_split);
	half = (nrst + 1) / 2;
	if (decode_part(buf, len, pool_a, sizeof pool_a, 0, 0, (long)half * per_seg, fb_split, &n1) != JDR_OK)
		check("worker A decoded its half", 0, "decode error");
	if (decode_part(buf, len, pool_b, sizeof pool_b, off[half - 1], (unsigned)half,
	                (long)(nrst + 1 - half) * per_seg, fb_split, &n2) != JDR_OK)
		check("worker B decoded its half", 0, "decode error");
	snprintf(info, sizeof info, "A=%u B=%u reference=%u", n1, n2, nref);
	check("the two workers covered every MCU exactly once", n1 + n2 == nref, info);

	for (i = 0; i < 240 * 240; i++) if (fb_ref[i] != fb_split[i]) diff++;
	snprintf(info, sizeof info, "%d of %d pixels differ", diff, 240 * 240);
	check("the split frame is identical to the sequential one", diff == 0, info);

	printf("failed=%d\n", fails);
	return fails != 0;
}
