/* Dual-core pipeline benchmark for the JPEG decoder - see pbench.h. */
#include <string.h>
#include "pbench.h"
#include "cyc.h"
#include "../jpeg/tjpgd.h"
#ifdef HAVE_ESP_NEW_JPEG
#include "esp_jpeg_dec.h"
#include "esp_heap_caps.h"
#include <stdlib.h>
#endif

#if defined(ESP_PLATFORM)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_attr.h"
#define PB_DUAL 1
#else
#define PB_DUAL 0               /* PC: the consumer runs inline (correctness only) */
#endif

#define PB_RING 4
#define FNV_INIT 2166136261u
#define FNV_P 16777619u
#define MB() __sync_synchronize()
#if PB_DUAL && defined(PB_B_IRAM)
#define PB_HOT IRAM_ATTR          /* branch B code in internal RAM instead of the shared flash cache */
#else
#define PB_HOT
#endif

const char *const pb_variant_name[PV_N] = {
	"jd_decomp (reference)", "1 core, TJpgDec colour", "1 core, table colour",
	"2 cores, TJpgDec colour", "2 cores, table colour", "2 cores lock-step, table",
#ifdef HAVE_ESP_NEW_JPEG
	"ESP_NEW_JPEG (Espressif)",
#endif
};

typedef struct { const uint8_t *p; size_t len, pos; } MemSrc;
typedef struct {
	jd_yuv_t yuv[JD_MAXBLK * 64];
	uint16_t x, y;
} Slot;

static uint8_t s_pool[TJPGD_WORKSPACE_SIZE] __attribute__((aligned(4)));
static Slot s_ring[PB_RING];
static volatile uint32_t s_head, s_tail, s_total, s_hash, s_busy_b;
static int s_fast;                      /* consumer uses the table colour conversion */
static JDEC s_jdc;                      /* consumer's private decoder view (TJpgDec colour path) */
static uint8_t s_cwork[16 * 16 * 3] __attribute__((aligned(4)));
static uint16_t s_out[16 * 16];

/* ---- table colour conversion, bit-exact with TJpgDec mcu_color() (JD_FORMAT 1, CVACC 1024) ---- */
static uint16_t s_cR[768], s_cG[768], s_cB[768];   /* clip + RGB565 field, index = value + 256 */
static int16_t s_tR[256], s_tB[256];
static int32_t s_tGb[256], s_tGr[256];

static void tables_init(void)
{
	int v, c;
	for (v = -256; v < 512; v++) {
		c = v < 0 ? 0 : v > 255 ? 255 : v;
		s_cR[v + 256] = (uint16_t)((c & 0xF8) << 8);
		s_cG[v + 256] = (uint16_t)((c & 0xFC) << 3);
		s_cB[v + 256] = (uint16_t)(c >> 3);
	}
	for (v = 0; v < 256; v++) {
		c = v - 128;
		s_tR[v] = (int16_t)((1435 * c) / 1024);     /* same integer expressions as TJpgDec */
		s_tB[v] = (int16_t)((1814 * c) / 1024);
		s_tGb[v] = 352 * c;
		s_tGr[v] = 731 * c;
	}
}

/* one 4:2:0 MCU (Y0 Y1 Y2 Y3 Cb Cr) -> 16x16 RGB565, raster order like mcu_color() */
static PB_HOT void fast_color(const jd_yuv_t *m, uint16_t *out)
{
	unsigned iy, cx;
	for (iy = 0; iy < 16; iy += 2) {
		const jd_yuv_t *y0 = m + ((iy >> 3) << 7) + (iy & 7) * 8, *y1 = y0 + 8;
		const jd_yuv_t *c = m + 256 + (iy >> 1) * 8;
		uint16_t *o0 = out + iy * 16, *o1 = o0 + 16;
		for (cx = 0; cx < 8; cx++) {
			int cb, cr, a, b, d, e;
			const uint16_t *pr, *pg, *pb;
			if (cx == 4) { y0 += 64 - 8; y1 += 64 - 8; }
			cb = c[cx]; cr = c[cx + 64];
			pr = s_cR + 256 + s_tR[cr];
			pg = s_cG + 256 - (s_tGb[cb] + s_tGr[cr]) / 1024;
			pb = s_cB + 256 + s_tB[cb];
			a = y0[0]; b = y0[1]; d = y1[0]; e = y1[1];
			y0 += 2; y1 += 2;
			o0[0] = pr[a] | pg[a] | pb[a]; o0[1] = pr[b] | pg[b] | pb[b];
			o1[0] = pr[d] | pg[d] | pb[d]; o1[1] = pr[e] | pg[e] | pb[e];
			o0 += 2; o1 += 2;
		}
	}
}

static int fast_ok(const JDEC *jd)
{
	return JD_FORMAT == 1 && jd->msx == 2 && jd->msy == 2 && jd->ncomp == 3 && jd->scale == 0 &&
	       jd->swap == 0 && (jd->width & 15) == 0 && (jd->height & 15) == 0;
}

static PB_HOT uint32_t hash_block(uint32_t h, const uint16_t *px, const JRECT *rc)
{
	unsigned n = (rc->right - rc->left + 1) * (rc->bottom - rc->top + 1), i;
	h = (h ^ rc->left) * FNV_P;
	h = (h ^ rc->top) * FNV_P;
	for (i = 0; i < n; i++) h = (h ^ px[i]) * FNV_P;
	return h;
}

/* branch B: A54 colour conversion + A55 output (hash stands in for the LCD push) */
static PB_HOT void consume(const Slot *sl)
{
	JRECT rc;
	if (s_fast) {
		fast_color(sl->yuv, s_out);
		rc.left = sl->x; rc.top = sl->y; rc.right = sl->x + 15; rc.bottom = sl->y + 15;
		s_hash = hash_block(s_hash, s_out, &rc);
	} else {
		JSTAGE cs;
		memset(&cs, 0, sizeof cs);
		cs.jd = &s_jdc; cs.x = sl->x; cs.y = sl->y;
		s_jdc.mcubuf = (jd_yuv_t *)sl->yuv;
		jd_stage_color(&cs);
		if (!cs.empty) s_hash = hash_block(s_hash, (const uint16_t *)s_jdc.workbuf, &cs.rect);
	}
}

#if PB_DUAL
static TaskHandle_t s_worker;

static PB_HOT void worker(void *arg)
{
	(void)arg;
	for (;;) {
		uint32_t t = 0, busy = 0, t0;
		ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
		for (;;) {
			while (t == s_head) {
				if (s_total == t) goto frame_done;
			}
			MB();
			t0 = cyc_now();
			consume(&s_ring[t % PB_RING]);
			busy += cyc_delta(t0, cyc_now());
			MB();
			s_tail = ++t;
		}
frame_done:
		s_busy_b = busy;
		MB();
		s_total = 0xFFFFFFFEu;          /* tell the producer the consumer has finished */
	}
}
#endif

static size_t in_mem(JDEC *jd, uint8_t *buf, size_t n)
{
	MemSrc *s = (MemSrc *)jd->device;
	if (n > s->len - s->pos) n = s->len - s->pos;
	if (buf) memcpy(buf, s->p + s->pos, n);
	s->pos += n;
	return n;
}

static uint32_t s_ref_hash;
static int out_ref(JDEC *jd, void *bmp, JRECT *rc)
{
	(void)jd;
	s_ref_hash = hash_block(s_ref_hash, (const uint16_t *)bmp, rc);
	return 1;
}

static int run_variant(const uint8_t *jpg, size_t len, int dual, int fast, int lock,
                       uint32_t *cyc, uint32_t *busy_a, uint32_t *busy_b, uint32_t *hash, uint32_t *mcus)
{
	JDEC jd;
	JSTAGE st;
	MemSrc src;
	JRESULT rc;
	uint32_t t0, ta, n = 0, ba = 0;

	src.p = jpg; src.len = len; src.pos = 0;
	jd.swap = 0;
	rc = jd_prepare(&jd, in_mem, s_pool, sizeof s_pool, &src);
	if (rc != JDR_OK) return rc;
	jd_stage_begin(&jd, &st, 0);
	s_jdc = jd;
	s_jdc.workbuf = s_cwork;
	s_fast = fast && fast_ok(&jd);
	s_hash = FNV_INIT;
	s_head = s_tail = 0;
	s_total = 0xFFFFFFFFu;
	s_busy_b = 0;
	MB();
	t0 = cyc_now();
#if PB_DUAL
	if (dual) xTaskNotifyGive(s_worker);
#else
	(void)dual; (void)lock;
#endif
	do {
		ta = cyc_now();
		rc = jd_stage_entropy(&st);                    /* A52 */
		if (rc != JDR_OK) break;
		Slot *sl = &s_ring[n % PB_RING];
#if PB_DUAL
		if (dual) {
			uint32_t tw = cyc_now();
			while (n - s_tail >= PB_RING) ;            /* ring full: wait for branch B */
			ta += cyc_delta(tw, cyc_now());            /* do not count waiting as busy */
			MB();
		}
#endif
		jd.mcubuf = sl->yuv;
		jd_stage_idct(&st);                            /* A53 */
		sl->x = st.x; sl->y = st.y;
		n++;
		ba += cyc_delta(ta, cyc_now());
#if PB_DUAL
		if (dual) {
			MB(); s_head = n;
			if (lock) while (s_tail != n) ;           /* lock-step: no overlap */
			continue;
		}
#endif
		consume(sl);                                   /* single core: A54 + A55 inline */
	} while (jd_stage_advance(&st));
#if PB_DUAL
	if (dual) {
		MB();
		s_total = n;                                   /* last MCU produced */
		while (s_total != 0xFFFFFFFEu) ;               /* wait for branch B to finish (AND convergence) */
		MB();
	}
#endif
	*cyc = cyc_delta(t0, cyc_now());
	*busy_a = ba;
	*busy_b = s_busy_b;
	*hash = s_hash;
	*mcus = n;
	return rc;
}

#ifdef HAVE_ESP_NEW_JPEG
/* Competing baseline: Espressif's esp_new_jpeg (SIMD on the S3), same frames, same clock source.
 * Block mode is used so its memory footprint is comparable with ours (16 lines at a time rather
 * than a whole 240x240 RGB565 frame).  Its IDCT and colour conversion are not TJpgDec's, so the
 * output is NOT bit-exact with the reference - this is a speed baseline only.  The timing covers
 * open, header parse, every process call and close, i.e. the whole decode of one frame. */
#ifndef PB_EJ_BLOCK
#define PB_EJ_BLOCK 1
#endif
static jpeg_dec_handle_t s_ej_h;      /* opened once, reused for every frame */
uint32_t g_pb_espjpeg_open;           /* cycles the one-off open cost took */
#define s_ej_open g_pb_espjpeg_open

static PB_HOT uint32_t espjpeg_frame(const uint8_t *jpg, size_t len, int *ok)
{
	jpeg_dec_handle_t h = NULL;
	jpeg_dec_config_t cfg = DEFAULT_JPEG_DEC_CONFIG();
	jpeg_dec_header_info_t info;
	jpeg_dec_io_t io;
	uint8_t *out = NULL;
	int outlen = 0, count = 0, i;
	uint32_t t0, used = 0;

	*ok = 0;
	cfg.output_type = JPEG_PIXEL_FORMAT_RGB565_LE;
	cfg.block_enable = PB_EJ_BLOCK;   /* 1: 16 lines per call (our memory profile); 0: whole frame */
	/* The handle is opened once and reused for every frame of the film: opening it per frame
	 * costs more than the decode itself for a 240x240 frame, and an MJPEG player would not do
	 * that.  s_ej_open holds the one-off cost so it can be reported separately. */
	t0 = cyc_now();
	if (s_ej_h) {
		h = s_ej_h;
	} else {
		if (jpeg_dec_open(&cfg, &h) != JPEG_ERR_OK) return 0;
		s_ej_h = h;
		s_ej_open = cyc_delta(t0, cyc_now());
		t0 = cyc_now();
	}
	io.inbuf = (uint8_t *)jpg;
	io.inbuf_len = (int)len;
	io.outbuf = NULL;
	if (jpeg_dec_parse_header(h, &io, &info) != JPEG_ERR_OK) return 0;
	if (jpeg_dec_get_outbuf_len(h, &outlen) != JPEG_ERR_OK ||
	    jpeg_dec_get_process_count(h, &count) != JPEG_ERR_OK) return 0;
	used = cyc_delta(t0, cyc_now());
	out = (uint8_t *)heap_caps_aligned_alloc(16, (size_t)outlen, MALLOC_CAP_8BIT);
	if (!out) return 0;
	io.outbuf = out;
	t0 = cyc_now();
	for (i = 0; i < count; i++)
		if (jpeg_dec_process(h, &io) != JPEG_ERR_OK) break;
	used += cyc_delta(t0, cyc_now());
	free(out);
	*ok = (i == count);
	return used;
}
#endif

void pb_init(void)
{
	tables_init();
#if PB_DUAL
	if (!s_worker)
		xTaskCreatePinnedToCore(worker, "pb_branchB", 4096, NULL, configMAX_PRIORITIES - 2, &s_worker,
		                        xPortGetCoreID() ? 0 : 1);   /* the other core */
#endif
}

int pb_frame(const uint8_t *jpg, size_t len, PBenchResult *r)
{
	JDEC jd;
	MemSrc src;
	JRESULT rc;
	uint32_t t0, cyc, ba, bb, h, n;
	int v;

	/* reference: unmodified jd_decomp() */
	src.p = jpg; src.len = len; src.pos = 0;
	jd.swap = 0;
	rc = jd_prepare(&jd, in_mem, s_pool, sizeof s_pool, &src);
	if (rc != JDR_OK) { r->errors++; return rc; }
	s_ref_hash = FNV_INIT;
	t0 = cyc_now();
	rc = jd_decomp(&jd, out_ref, 0);
	r->cyc[PV_REF] += cyc_delta(t0, cyc_now());
	if (rc != JDR_OK) { r->errors++; return rc; }
	r->hash_ok[PV_REF]++;

	for (v = PV_SC_ORIG; v < PV_N; v++) {
		int dual = (v == PV_DC_ORIG || v == PV_DC_FAST || v == PV_DC_FAST_LOCK);
		int fast = (v == PV_SC_FAST || v == PV_DC_FAST || v == PV_DC_FAST_LOCK);
		rc = run_variant(jpg, len, dual, fast, v == PV_DC_FAST_LOCK, &cyc, &ba, &bb, &h, &n);
		if (rc != JDR_OK) { r->errors++; return rc; }
		r->cyc[v] += cyc;
		r->busy_a[v] += ba;
		r->busy_b[v] += bb;
		if (h == s_ref_hash) r->hash_ok[v]++;
		if (v == PV_SC_ORIG) r->mcus += n;
	}
#ifdef HAVE_ESP_NEW_JPEG
	{
		int ok = 0;
		uint32_t c = espjpeg_frame(jpg, len, &ok);
		if (!ok) r->errors++;
		r->cyc[PV_ESPJPEG] += c;      /* hash_ok stays 0: different arithmetic, see the comment */
	}
#endif
	r->frames++;
	return 0;
}
