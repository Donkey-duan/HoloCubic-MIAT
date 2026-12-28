/* JPEG stage benchmark + bit-exact check (shared by PC and ESP32-S3 builds). */
#include <string.h>
#include "jbench.h"
#include "cyc.h"
#include "../jpeg/tjpgd.h"

typedef struct { const uint8_t *p; size_t len, pos; } MemSrc;

static uint8_t s_pool[TJPGD_WORKSPACE_SIZE] __attribute__((aligned(4)));
#ifndef JB_HASH_ONLY
static uint16_t s_fb_ref[JB_MAX_W * JB_MAX_H];
static uint16_t s_fb_stg[JB_MAX_W * JB_MAX_H];
static uint16_t *s_fb_target;
#else
/* small-memory targets (ESP32-S3 without PSRAM): compare FNV-1a hashes of the
   MCU output streams instead of two frame buffers; a difference counts as one
   mismatching frame. */
static uint32_t s_hash_ref, s_hash_stg, *s_hash_target;
#endif
static uint16_t s_fb_w;

static size_t in_mem(JDEC *jd, uint8_t *buf, size_t n)
{
	MemSrc *s = (MemSrc *)jd->device;
	if (n > s->len - s->pos) n = s->len - s->pos;
	if (buf) memcpy(buf, s->p + s->pos, n);
	s->pos += n;
	return n;
}

#ifdef JB_HASH_ONLY
static void blit(const uint16_t *src, const JRECT *rc)
{
	unsigned n = (rc->right - rc->left + 1) * (rc->bottom - rc->top + 1), i;
	uint32_t h = *s_hash_target;
	h = (h ^ rc->left) * 16777619u;
	h = (h ^ rc->top) * 16777619u;
	for (i = 0; i < n; i++) h = (h ^ src[i]) * 16777619u;
	*s_hash_target = h;
}
#else
static void blit(const uint16_t *src, const JRECT *rc)
{
	unsigned w = rc->right - rc->left + 1, x, y;
	for (y = rc->top; y <= rc->bottom; y++)
		for (x = 0; x < w; x++)
			if (y < JB_MAX_H && rc->left + x < JB_MAX_W)
				s_fb_target[y * s_fb_w + rc->left + x] = *src++;
			else
				src++;
}
#endif

static int out_ref(JDEC *jd, void *bmp, JRECT *rc)
{
	(void)jd;
	blit((const uint16_t *)bmp, rc);
	return 1;
}

size_t jb_next_frame(const uint8_t *buf, size_t len, size_t *pos, size_t *start)
{
	size_t i = *pos, s;
	while (i + 1 < len && !(buf[i] == 0xFF && buf[i + 1] == 0xD8)) i++;
	if (i + 1 >= len) return 0;
	s = i;
	i += 2;
	while (i + 1 < len && !(buf[i] == 0xFF && buf[i + 1] == 0xD9)) i++;
	if (i + 1 >= len) return 0;
	*start = s;
	*pos = i + 2;
	return i + 2 - s;
}

int jb_frame(const uint8_t *jpg, size_t len, JBenchResult *r,
             FILE *gold_idct, FILE *gold_color, uint16_t *fb_out)
{
	JDEC jd;
	JSTAGE st;
	MemSrc src;
	JRESULT rc;
	uint32_t t0, t1;
	unsigned blk, i, n;
	int32_t coef_copy[JD_MAXBLK][64];

	/* ---- reference: original jd_decomp() ---- */
	src.p = jpg; src.len = len; src.pos = 0;
	jd.swap = 0;
	rc = jd_prepare(&jd, in_mem, s_pool, sizeof s_pool, &src);
	if (rc != JDR_OK) { if (!r->last_error) r->last_error = rc; return rc; }
	if (jd.width > JB_MAX_W || jd.height > JB_MAX_H) return JDR_PAR;
#ifdef JB_HASH_ONLY
	s_hash_ref = 2166136261u; s_hash_target = &s_hash_ref; s_fb_w = jd.width;
#else
	s_fb_target = s_fb_ref; s_fb_w = jd.width;
#endif
	t0 = cyc_now();
	rc = jd_decomp(&jd, out_ref, 0);
	t1 = cyc_now();
	r->t_reference += cyc_delta(t0, t1);
	if (rc != JDR_OK) { if (!r->last_error) r->last_error = rc; return rc; }

	/* ---- stage decoder (A51..A55) ---- */
	src.pos = 0;
	jd.swap = 0;
	rc = jd_prepare(&jd, in_mem, s_pool, sizeof s_pool, &src);   /* A51 */
	if (rc != JDR_OK) return rc;
#ifdef JB_HASH_ONLY
	s_hash_stg = 2166136261u; s_hash_target = &s_hash_stg;
#else
	s_fb_target = s_fb_stg; s_fb_w = jd.width;
#endif
	jd_stage_begin(&jd, &st, 0);
	do {
		t0 = cyc_now();
		rc = jd_stage_entropy(&st);                               /* A52 */
		t1 = cyc_now();
		r->t_entropy += cyc_delta(t0, t1);
		if (rc != JDR_OK) { if (!r->last_error) r->last_error = rc; return rc; }

		if (gold_idct) memcpy(coef_copy, st.coef, sizeof coef_copy);
		t0 = cyc_now();
		jd_stage_idct(&st);                                       /* A53 */
		t1 = cyc_now();
		r->t_idct += cyc_delta(t0, t1);

		for (blk = 0; blk < st.nblk; blk++) {
			if (st.mode[blk] == JD_BLK_IDCT) r->blk_idct++;
			else if (st.mode[blk] == JD_BLK_DCFILL) r->blk_dcfill++;
			else r->blk_other++;
			if (gold_idct && st.mode[blk] <= JD_BLK_DCFILL) {
				/* one vector = mode, 64 coefficients, 64 expected outputs */
				fprintf(gold_idct, "%u\n", st.mode[blk]);
				for (i = 0; i < 64; i++) fprintf(gold_idct, "%ld ", (long)coef_copy[blk][i]);
				fprintf(gold_idct, "\n");
				for (i = 0; i < 64; i++) fprintf(gold_idct, "%d ", (int)jd.mcubuf[blk * 64 + i]);
				fprintf(gold_idct, "\n");
			}
		}

		if (gold_color) {   /* MCU samples before colour conversion */
			n = st.nblk * 64;
			fprintf(gold_color, "%u %u %u\n", jd.msx * 8, jd.msy * 8, jd.swap);
			for (i = 0; i < n; i++) fprintf(gold_color, "%d ", (int)jd.mcubuf[i]);
			fprintf(gold_color, "\n");
		}

		t0 = cyc_now();
		rc = jd_stage_color(&st);                                 /* A54 */
		t1 = cyc_now();
		r->t_color += cyc_delta(t0, t1);
		if (rc != JDR_OK) return rc;

		if (gold_color) {
			n = (st.rect.right - st.rect.left + 1) * (st.rect.bottom - st.rect.top + 1);
			for (i = 0; i < n; i++) fprintf(gold_color, "%u ", ((uint16_t *)jd.workbuf)[i]);
			fprintf(gold_color, "\n");
		}

		t0 = cyc_now();
		if (!st.empty) blit((const uint16_t *)jd.workbuf, &st.rect);   /* A55 (LCD push stub) */
		t1 = cyc_now();
		r->t_output += cyc_delta(t0, t1);
		r->mcus++;
	} while (jd_stage_advance(&st));

#ifdef JB_HASH_ONLY
	(void)fb_out;
	if (s_hash_ref != s_hash_stg) r->mismatches++;
#else
	n = (unsigned)jd.width * jd.height;
	for (i = 0; i < n; i++)
		if (s_fb_ref[i] != s_fb_stg[i]) r->mismatches++;
	if (fb_out) memcpy(fb_out, s_fb_stg, n * sizeof(uint16_t));
#endif
	r->frames++;
	return 0;
}
