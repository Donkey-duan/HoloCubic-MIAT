#include <string.h>
#include "rstbench.h"
#include "cyc.h"
#include "../jpeg/tjpgd.h"
#ifdef FAST_COLOR
#include "../core/fastcolor.h"
#endif
#if defined(ESP_PLATFORM)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#define RB_DUAL 1
#else
#define RB_DUAL 0
#endif

typedef struct { const uint8_t *p; size_t len, pos; } MemSrc;

static size_t in_mem(JDEC *jd, uint8_t *buf, size_t n)
{
	MemSrc *s = (MemSrc *)jd->device;
	if (n > s->len - s->pos) n = s->len - s->pos;
	if (buf) memcpy(buf, s->p + s->pos, n);
	s->pos += n;
	return n;
}

/* commutative, so the sequential and the split decode give the same value for the same pixels */
static uint32_t mcu_sum(const JSTAGE *st, const uint16_t *px)
{
	unsigned w = (unsigned)(st->rect.right - st->rect.left + 1);
	unsigned h = (unsigned)(st->rect.bottom - st->rect.top + 1), i, n = w * h;
	uint32_t s = 0;
	for (i = 0; i < n; i++) s += (uint32_t)px[i] * (uint32_t)(i + 1);
	return s + (uint32_t)st->rect.left * 7919u + (uint32_t)st->rect.top * 104729u;
}

static size_t s_scan0;                  /* byte offset of the first entropy byte of a frame */
static volatile uint32_t s_next;        /* next unclaimed segment: the two cores share this */
static unsigned s_nseg, s_per;
static size_t s_off[64];

/* decode exactly one restart segment on a JDEC that is already prepared; cheap, so a worker can
 * take segments one at a time and the two cores balance themselves */
static JRESULT decode_seg(JDEC *jd, MemSrc *src, size_t off, unsigned seg, long mcus, uint32_t *sum)
{
	JSTAGE st;
	JRESULT rc;
	long n = 0;

	if (seg == 0) { src->pos = s_scan0; rc = jd_stage_seek(jd, &st, 0, 0); st.rsc = 0; }
	else { src->pos = off; rc = jd_stage_seek(jd, &st, 0, seg); }
	if (rc != JDR_OK) return rc;
	do {
		rc = jd_stage_entropy(&st);
		if (rc != JDR_OK) return rc;
		jd_stage_idct(&st);
#ifdef FAST_COLOR
		if (fc_ok(jd)) {
			fc_mcu(jd->mcubuf, (uint16_t *)jd->workbuf);
			st.rect.left = st.x; st.rect.top = st.y;
			st.rect.right = st.x + 15; st.rect.bottom = st.y + 15;
			st.empty = 0;
		} else
#endif
		{ rc = jd_stage_color(&st); if (rc != JDR_OK) return rc; }
		if (!st.empty) *sum += mcu_sum(&st, (const uint16_t *)jd->workbuf);
		if (++n >= mcus) break;
	} while (jd_stage_advance(&st));
	return JDR_OK;
}

/* decode `mcus` MCUs from restart segment `seg`; mcus < 0 = to the end of the frame */
static JRESULT decode_range(JDEC *jd, uint8_t *pool, size_t poolsz, MemSrc *src,
                            size_t off, unsigned seg, long mcus, uint32_t *sum, unsigned *done)
{
	JSTAGE st;
	JRESULT rc;
	long n = 0;

	src->pos = 0;
	jd->swap = 0;
	rc = jd_prepare(jd, in_mem, pool, poolsz, src);
	if (rc != JDR_OK) return rc;
	if (seg == 0) rc = jd_stage_begin(jd, &st, 0);
	else { src->pos = off; rc = jd_stage_seek(jd, &st, 0, seg); }
	if (rc != JDR_OK) return rc;
	do {
		rc = jd_stage_entropy(&st);
		if (rc != JDR_OK) return rc;
		jd_stage_idct(&st);
#ifdef FAST_COLOR
		if (fc_ok(jd)) {
			fc_mcu(jd->mcubuf, (uint16_t *)jd->workbuf);
			st.rect.left = st.x; st.rect.top = st.y;
			st.rect.right = st.x + 15; st.rect.bottom = st.y + 15;
			st.empty = 0;
		} else
#endif
		{ rc = jd_stage_color(&st); if (rc != JDR_OK) return rc; }
		if (!st.empty) *sum += mcu_sum(&st, (const uint16_t *)jd->workbuf);
		n++;
		if (mcus >= 0 && n >= mcus) break;
	} while (jd_stage_advance(&st));
	*done = (unsigned)n;
	return JDR_OK;
}

/* one worker's share of a frame: take segments until none are left */
static uint32_t take_segments(JDEC *jd, MemSrc *src, uint32_t *sum, unsigned *mcus)
{
	uint32_t k, t0 = cyc_now();
	*sum = 0; *mcus = 0;
	while ((k = (uint32_t)__sync_fetch_and_add(&s_next, 1)) < s_nseg) {
		if (decode_seg(jd, src, k ? s_off[k - 1] : 0, k, (long)s_per, sum) != JDR_OK) break;
		*mcus += s_per;
	}
	return cyc_delta(t0, cyc_now());
}

#ifdef RB_RAMSRC
static uint8_t s_ram[24576];            /* one frame, so neither worker reads through flash */
#endif
static JDEC s_jd_a, s_jd_b;
static uint8_t s_pool_a[TJPGD_WORKSPACE_SIZE] __attribute__((aligned(4)));
static uint8_t s_pool_b[TJPGD_WORKSPACE_SIZE] __attribute__((aligned(4)));
static MemSrc s_src_a, s_src_b;

#if RB_DUAL
static TaskHandle_t s_w, s_main;
static volatile uint32_t s_b_sum, s_b_done, s_b_busy, s_b_prep;
static const uint8_t *s_b_jpg; static size_t s_b_len, s_b_off;
static unsigned s_b_seg; static long s_b_mcus;

static void rb_worker(void *arg)
{
	(void)arg;
	for (;;) {
		uint32_t sum = 0;
		unsigned mcus = 0;
		ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
		s_src_b.p = s_b_jpg; s_src_b.len = s_b_len; s_src_b.pos = 0;
		s_jd_b.swap = 0;
		{
			uint32_t tp = cyc_now();
			JRESULT rc = jd_prepare(&s_jd_b, in_mem, s_pool_b, sizeof s_pool_b, &s_src_b);
			s_b_prep = cyc_delta(tp, cyc_now());
			s_b_busy = (rc == JDR_OK) ? s_b_prep + take_segments(&s_jd_b, &s_src_b, &sum, &mcus) : 0;
		}
		s_b_sum = sum;
		s_b_done = mcus;
		xTaskNotifyGive(s_main);
	}
}
#endif

/* first entropy byte of the scan: past the SOS marker and its header */
static size_t scan_start(const uint8_t *d, size_t len)
{
	size_t i;
	for (i = 2; i + 3 < len; i++)
		if (d[i] == 0xFF && d[i + 1] == 0xDA)
			return i + 2 + (((size_t)d[i + 2] << 8) | d[i + 3]);
	return 0;
}

/* offsets of the first entropy byte after each RSTn marker */
static int rst_offsets(const uint8_t *d, size_t len, size_t *off, int max)
{
	size_t i;
	int n = 0;
	for (i = 0; i + 1 < len && n < max; i++)
		if (d[i] == 0xFF && d[i + 1] >= 0xD0 && d[i + 1] <= 0xD7) { off[n++] = i + 2; i++; }
	return n;
}

int rst_bench(const uint8_t *mjpeg, size_t len, RstResult *r)
{
	size_t pos = 0;
	memset(r, 0, sizeof *r);
#if RB_DUAL
	if (!s_w) {
		s_main = xTaskGetCurrentTaskHandle();
		xTaskCreatePinnedToCore(rb_worker, "rb_w", 8192, NULL, configMAX_PRIORITIES - 2, &s_w,
		                        xPortGetCoreID() ? 0 : 1);
	}
#endif
	for (;;) {
		size_t e, flen, off[64];
		uint32_t s1 = 0, s2 = 0, t0;
		unsigned n1 = 0, n2 = 0, nref = 0;
		int nrst, per;
		const uint8_t *f;

		for (e = pos; e + 1 < len && !(mjpeg[e] == 0xFF && mjpeg[e + 1] == 0xD9); e++) {}
		if (e + 1 >= len) break;
		f = mjpeg + pos; flen = e + 2 - pos; pos = e + 2;
#ifdef RB_RAMSRC
		/* Measured and kept only as evidence: both workers read the frame from internal RAM
		 * instead of pulling every refill through the flash cache they share.  On the K10 this
		 * changed the split time by 0.01 ms, so the shared flash data path is not the cost. */
		if (flen <= sizeof s_ram) { memcpy(s_ram, f, flen); f = s_ram; }
#endif
		nrst = rst_offsets(f, flen, off, 64);
		if (nrst < 3) continue;                       /* not splittable */

		/* one core, the whole frame */
		s_src_a.p = f; s_src_a.len = flen;
		t0 = cyc_now();
		if (decode_range(&s_jd_a, s_pool_a, sizeof s_pool_a, &s_src_a, 0, 0, -1, &s1, &nref) != JDR_OK)
			continue;
		r->cyc_1core += cyc_delta(t0, cyc_now());
		per = (int)(nref / (unsigned)(nrst + 1));
		if (per <= 0) continue;

		/* both cores, pulling restart segments from one shared counter: whoever finishes a
		 * segment takes the next, so the halves balance themselves whatever the content costs */
		s2 = 0;
		s_scan0 = scan_start(f, flen);
		s_nseg = (unsigned)(nrst + 1);
		s_per = (unsigned)per;
		memcpy(s_off, off, sizeof(size_t) * (size_t)nrst);
		s_next = 0;
#if RB_DUAL
		s_b_jpg = f; s_b_len = flen;
		t0 = cyc_now();
		xTaskNotifyGive(s_w);
		{
			uint32_t sa = 0;
			s_src_a.p = f; s_src_a.len = flen; s_src_a.pos = 0;
			s_jd_a.swap = 0;
			{
				uint32_t tp = cyc_now();
				JRESULT rc = jd_prepare(&s_jd_a, in_mem, s_pool_a, sizeof s_pool_a, &s_src_a);
				uint32_t pc = cyc_delta(tp, cyc_now());
				r->prep += pc;
				if (rc == JDR_OK) r->busy_a += pc + take_segments(&s_jd_a, &s_src_a, &sa, &n1);
			}
			s2 += sa;
		}
		ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
		r->cyc_2core += cyc_delta(t0, cyc_now());
		r->busy_b += s_b_busy;
		r->prep += s_b_prep;
		s2 += s_b_sum;
		n2 = s_b_done;
#else
		{
			uint32_t sa = 0, sb = 0;
			t0 = cyc_now();
			s_src_a.p = f; s_src_a.len = flen; s_src_a.pos = 0;
			s_jd_a.swap = 0;
			if (jd_prepare(&s_jd_a, in_mem, s_pool_a, sizeof s_pool_a, &s_src_a) == JDR_OK)
				take_segments(&s_jd_a, &s_src_a, &sa, &n1);
			s_src_b.p = f; s_src_b.len = flen; s_src_b.pos = 0;
			s_jd_b.swap = 0;
			if (jd_prepare(&s_jd_b, in_mem, s_pool_b, sizeof s_pool_b, &s_src_b) == JDR_OK)
				take_segments(&s_jd_b, &s_src_b, &sb, &n2);
			r->cyc_2core += cyc_delta(t0, cyc_now());
			s2 += sa + sb;
		}
#endif
		if (s1 != s2 || n1 + n2 != nref) r->mismatch++;
		r->segs += (uint32_t)(nrst + 1);
		r->frames++;
	}
	return (int)r->frames;
}
