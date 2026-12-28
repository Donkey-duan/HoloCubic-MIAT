/* fastbench.c - core/fastdec.c on the chip: (1) the vector colour conversion against the C one on random input,
 * (2) every picture of the embedded films and photos, MCU by MCU, against TJpgDec, with the cycles of each stage. */
#include <string.h>
#include "../core/fastdec.h"
#include "../hal/hal.h"
#include "../fw/src/files_gen.h"
#include "jbench.h"
#include "cyc.h"
#ifdef FD_IN_FLASH
#define FD_WHERE "flash"
#else
#define FD_WHERE "internal RAM"
#endif
typedef struct { const uint8_t *p; size_t len, pos; } Src;
static size_t rd(JDEC *jd, uint8_t *b, size_t n)
{
	Src *s = (Src *)jd->device;
	if (n > s->len - s->pos) n = s->len - s->pos;
	if (b) memcpy(b, s->p + s->pos, n);
	s->pos += n; return n;
}
static uint8_t pa[TJPGD_WORKSPACE_SIZE] __attribute__((aligned(4))), pb[TJPGD_WORKSPACE_SIZE] __attribute__((aligned(4)));
static JDEC ja, jb;
static JSTAGE sa, sb;
static jd_yuv_t yuv[384] __attribute__((aligned(16)));
static uint16_t strip[FD_STRIDE * 16] __attribute__((aligned(16))), other[FD_STRIDE * 16] __attribute__((aligned(16)));
static uint32_t rnd = 1;
static uint32_t next(void) { rnd = rnd * 1664525u + 1013904223u; return rnd >> 8; }

static void random_input(void)
{
	uint32_t bad = 0, t, cv = 0, cc = 0, n = 3000;
	for (uint32_t i = 0; i < n; i++) {
		int wide = i & 1;
		for (int k = 0; k < 384; k++) yuv[k] = (jd_yuv_t)(wide ? (int)(next() % 1600) - 600 : (int)(next() & 255));
		unsigned x = (next() % 15) * 16;
		t = cyc_now(); fd_color(yuv, strip + x); cv += cyc_delta(t, cyc_now());
		t = cyc_now(); fd_color_c(yuv, other + x); cc += cyc_delta(t, cyc_now());
		for (int y = 0; y < 16; y++) if (memcmp(strip + x + y * FD_STRIDE, other + x + y * FD_STRIDE, 32)) {
			if (!bad) for (int q = 0; q < 16; q++) if (strip[x + y * FD_STRIDE + q] != other[x + y * FD_STRIDE + q]) {
				unsigned c = 256 + (y >> 1) * 8 + (q >> 1);
				hal_log("[fast] first difference: row %d col %d got %04X want %04X (Y %d Cb %d Cr %d)", y, q, strip[x + y * FD_STRIDE + q], other[x + y * FD_STRIDE + q],
				        yuv[(y >> 3) * 128 + (q >> 3) * 64 + (y & 7) * 8 + (q & 7)], yuv[c], yuv[c + 64]);
				break;
			}
			bad++; break;
		}
	}
	hal_log("[fast] build: huffman table %d bits, code in %s", JD_HUFF_BIT, FD_WHERE);
	hal_log("[fast] random MCUs %u: %u differ; cycles per MCU vector %u, C %u", (unsigned)n, (unsigned)bad, (unsigned)(cv / n), (unsigned)(cc / n));
}

static void set(const char *name, const uint8_t *d, size_t len)
{
	size_t pos = 0, st, n;
	uint32_t frames = 0, mcus = 0, flat = 0, bad = 0;
	uint64_t cr = 0, c[4] = { 0, 0, 0, 0 };
	while ((n = jb_next_frame(d, len, &pos, &st)) != 0) {
		Src a = { d + st, n, 0 }, b = { d + st, n, 0 };
		uint32_t t = cyc_now();
		if (jd_prepare(&ja, rd, pa, sizeof pa, &a)) { bad++; continue; }
		cr += cyc_delta(t, cyc_now());
		t = cyc_now(); jd_prepare(&jb, rd, pb, sizeof pb, &b); c[0] += cyc_delta(t, cyc_now());
		if (!fd_ok(&jb)) { hal_log("[fast] %s: not this path", name); return; }
		jd_stage_begin(&ja, &sa, 0); jd_stage_begin(&jb, &sb, 0);
		frames++;
		int more;
		do {
			FdInfo fi;
			uint16_t *o = strip + sb.x;
			t = cyc_now(); JRESULT ra = jd_stage_entropy(&sa); jd_stage_idct(&sa); jd_stage_color(&sa); cr += cyc_delta(t, cyc_now());
			t = cyc_now(); JRESULT rb = fd_entropy(&sb, &fi); c[1] += cyc_delta(t, cyc_now());
			if (ra || rb) { bad++; break; }
			if (fi.flat) { uint16_t v[4]; t = cyc_now(); fd_flat(&sb, v); fd_fill(v, o); c[3] += cyc_delta(t, cyc_now()); flat++; }
			else {
				t = cyc_now(); fd_idct(&sb, &fi, yuv); c[2] += cyc_delta(t, cyc_now());
				t = cyc_now(); fd_color(yuv, o); c[3] += cyc_delta(t, cyc_now());
			}
			const uint16_t *w = (const uint16_t *)ja.workbuf;
			for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
				uint16_t v = o[y * FD_STRIDE + x];
				if ((uint16_t)(v >> 8 | v << 8) != w[y * 16 + x]) { bad++; y = 16; break; }
			}
			mcus++;
			more = jd_stage_advance(&sa); jd_stage_advance(&sb);
		} while (more);
	}
	if (!frames) return;
	hal_log("[fast] %s: pictures %u, MCUs %u (flat %u %%), MCUs that differ from TJpgDec %u", name, (unsigned)frames, (unsigned)mcus, (unsigned)(100 * flat / mcus), (unsigned)bad);
	hal_log("[fast] %s: ms per picture at 240 MHz: TJpgDec %.2f, this %.2f = header %.2f + A52 %.2f + A53 %.2f + A54 %.2f", name, cr / 240e3 / frames,
	        (c[0] + c[1] + c[2] + c[3]) / 240e3 / frames, c[0] / 240e3 / frames, c[1] / 240e3 / frames, c[2] / 240e3 / frames, c[3] / 240e3 / frames);
}

void fast_bench(void)
{
	random_input();
	for (int i = 0; i < g_emb_count; i++) if (strncmp(g_emb_files[i].path, "/system/", 8)) set(g_emb_files[i].path, g_emb_files[i].data, g_emb_files[i].len);
	hal_log("[fast] done");
}
