/* main.cpp - ESP32-S3 entry point of the MIAT-reconstructed HoloCubic firmware.
 * MIAT structure: rst(); while (1) { grafcet0(); }   (Arduino calls loop() forever)
 * Everything else here is measurement for the verification chapter:
 *   - per-scan execution time (controller-only scans vs decoder scans)
 *   - decode time per image / video frame (real time, micros())
 *   - IMU sampling interval (gesture response)
 *   - state-register trace hash + pixel-stream hash (compare with the PC run)
 *   - optional stage profile of the JPEG decoder (CCOUNT, RUN_JBENCH=1)
 */
#include <Arduino.h>
#include "esp_system.h"
extern "C" {
#include "../../core/miat_sys.h"
#include "../../core/trace.h"
#include "../../core/scenario.h"
#include "../../core/hw_accel.h"
#include "../../prof/cyc.h"
#include "../../prof/jbench.h"
#include "../../prof/pbench.h"
#include "../../prof/rstbench.h"
#include "../../hal/hal.h"
uint64_t g_prof[6];
uint32_t g_dropped_frames;
}
#include "hal_fw.h"
#include "files_gen.h"

#ifndef TRACE_LINES
#define TRACE_LINES 120
#endif
#ifndef RUN_JBENCH
#define RUN_JBENCH 0
#endif
#ifndef RUN_LEAKBENCH
#define RUN_LEAKBENCH 0
#endif
#if RUN_LEAKBENCH
extern "C" void leak_bench(void);
#endif
#ifdef RUN_FASTBENCH
extern "C" void fast_bench(void);
#endif
#ifdef CMP_SERIAL
void cmp_wait(void);
void cmp_tick(void);
#endif
#ifndef RUN_RSTBENCH
#define RUN_RSTBENCH 0
#endif
#ifndef RUN_PBENCH
#define RUN_PBENCH 0
#endif

typedef struct { uint32_t n, max; uint64_t sum; } Stat;
static void stat_add(Stat *s, uint32_t v) { s->n++; s->sum += v; if (v > s->max) s->max = v; }
static double stat_avg(const Stat *s) { return s->n ? (double)s->sum / s->n : 0.0; }

static Stat s_scan_ctrl, s_scan_dec, s_dec_still, s_dec_video, s_dec_menu;
static uint32_t s_scan, s_lines, s_t_dec0, s_report_ms;
static int s_prev51, s_prev_end, s_done;

static void emit_trace(const char *l)
{
	if (s_lines++ < TRACE_LINES) Serial.println(l);
}

#ifdef VID_TIMEBASE
static uint32_t s_vp_ms;
#endif

static void print_summary(const char *title)
{
	double mhz = getCpuFrequencyMhz();
	Serial.printf("\n==== %s ====\n", title);
	Serial.printf("scans=%u imu_samples=%u gestures=%u images=%u video_frames=%u mcus=%u decode_errors=%u dropped=%u\n",
	              (unsigned)s_scan, (unsigned)hal_fw_imu_samples(), (unsigned)g_stats.gestures, (unsigned)g_stats.images,
	              (unsigned)g_stats.frames, (unsigned)g_stats.mcus, (unsigned)g_stats.decode_errors, (unsigned)g_dropped_frames);
	Serial.printf("trace_hash=%08X register_changes=%u frames_drawn=%u pixel_stream_hash=%08X\n",
	              (unsigned)trace_hash(), (unsigned)trace_transitions(), (unsigned)hal_fw_frames(), (unsigned)hal_fw_pix_hash());
#ifdef VID_TIMEBASE
	{ char vp[160]; vidPaceReport(vp, (int)sizeof vp); Serial.printf("%s cpu=%d MHz\n", vp, (int)mhz); }
#endif
	Serial.printf("scan_us controller-only: avg=%.2f max=%.2f (n=%u) | decoder: avg=%.2f max=%.2f (n=%u)\n",
	              stat_avg(&s_scan_ctrl) / mhz, s_scan_ctrl.max / mhz, (unsigned)s_scan_ctrl.n,
	              stat_avg(&s_scan_dec) / mhz, s_scan_dec.max / mhz, (unsigned)s_scan_dec.n);
	Serial.printf("decode_ms photo: avg=%.2f max=%.2f (n=%u) | video frame: avg=%.2f max=%.2f (n=%u) | menu: avg=%.2f (n=%u)\n",
	              stat_avg(&s_dec_still) / 1000, s_dec_still.max / 1000.0, (unsigned)s_dec_still.n,
	              stat_avg(&s_dec_video) / 1000, s_dec_video.max / 1000.0, (unsigned)s_dec_video.n,
	              stat_avg(&s_dec_menu) / 1000, (unsigned)s_dec_menu.n);
	Serial.printf("imu_interval_ms avg=%.2f max=%.2f window_max=%.2f late(>210ms)=%u of %u\n",
	              hal_fw_imu_gap_avg_us() / 1000.0, hal_fw_imu_gap_max_us() / 1000.0,
	              hal_fw_imu_gap_win_us() / 1000.0, (unsigned)hal_fw_imu_gap_late(), (unsigned)hal_fw_imu_samples());
	if (g_stats.mcus)
		Serial.printf("cycles/MCU in G5: A52=%.0f A53=%.0f A54=%.0f A55=%.0f accel-wait=%.0f (A51 total %.0f)\n",
		              (double)g_prof[1] / g_stats.mcus, (double)g_prof[2] / g_stats.mcus, (double)g_prof[3] / g_stats.mcus,
		              (double)g_prof[4] / g_stats.mcus, (double)g_prof[5] / g_stats.mcus, (double)g_prof[0]);
#ifdef HW_ACCEL
	Serial.printf("accelerator model clocks total=%llu (%.1f per MCU)\n", (unsigned long long)hw_pp_clocks_total(),
	              g_stats.mcus ? (double)hw_pp_clocks_total() / g_stats.mcus : 0.0);
#endif
	Serial.printf("heap free=%u min_free=%u\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());
}

#if RUN_JBENCH
static void jbench_set(const char *name, const uint8_t *const *data, const size_t *len, int nfiles, int mjpeg)
{
	JBenchResult r;
	memset(&r, 0, sizeof r);
	for (int f = 0; f < nfiles; f++) {
		if (!mjpeg) { jb_frame(data[f], len[f], &r, NULL, NULL, NULL); continue; }
		size_t pos = 0, st, n;
		while ((n = jb_next_frame(data[f], len[f], &pos, &st)) != 0) jb_frame(data[f] + st, n, &r, NULL, NULL, NULL);
	}
	double m = r.mcus ? r.mcus : 1, tot = (double)(r.t_entropy + r.t_idct + r.t_color + r.t_output);
	Serial.printf("[jbench] %s frames=%u mcus=%u blocks idct=%u dc=%u mismatching_frames=%u err=%d\n", name,
	              (unsigned)r.frames, (unsigned)r.mcus, (unsigned)r.blk_idct, (unsigned)r.blk_dcfill,
	              (unsigned)r.mismatches, r.last_error);
	Serial.printf("[jbench] %s cycles/MCU A52=%.0f A53=%.0f A54=%.0f A55=%.0f sum=%.0f reference=%.0f | share %.1f/%.1f/%.1f/%.1f %%\n",
	              name, r.t_entropy / m, r.t_idct / m, r.t_color / m, r.t_output / m, tot / m, r.t_reference / m,
	              100 * r.t_entropy / tot, 100 * r.t_idct / tot, 100 * r.t_color / tot, 100 * r.t_output / tot);
	Serial.printf("[jbench] %s ms/frame at %u MHz: stage=%.2f reference=%.2f\n", name, (unsigned)getCpuFrequencyMhz(),
	              tot / r.frames / getCpuFrequencyMhz() / 1000, (double)r.t_reference / r.frames / getCpuFrequencyMhz() / 1000);
}

static void run_jbench(void)
{
	const uint8_t *img[6];
	size_t il[6];
	int ni = 0;
	for (int i = 0; i < g_emb_count; i++)
		if (strncmp(g_emb_files[i].path, "/image/", 7) == 0 && ni < 6) { img[ni] = g_emb_files[i].data; il[ni] = g_emb_files[i].len; ni++; }
	jbench_set("photos", img, il, ni, 0);
	for (int i = 0; i < g_emb_count; i++)
		if (strncmp(g_emb_files[i].path, "/movie/", 7) == 0) {
			const uint8_t *d = g_emb_files[i].data;
			size_t l = g_emb_files[i].len;
			jbench_set(g_emb_files[i].path + 7, &d, &l, 1, 1);
		}
}
#endif

#if RUN_PBENCH
/* dual-core pipeline benchmark: branch A (A52+A53) on this core, branch B (A54+A55) on the other */
static void pbench_set(const char *name, const uint8_t *const *data, const size_t *len, int nfiles)
{
	PBenchResult r;
	memset(&r, 0, sizeof r);
	for (int f = 0; f < nfiles; f++) {
		size_t pos = 0, st, n;
		while ((n = jb_next_frame(data[f], len[f], &pos, &st)) != 0) pb_frame(data[f] + st, n, &r);
	}
	double mhz = getCpuFrequencyMhz(), ref = (double)r.cyc[PV_REF];
	Serial.printf("[pbench] %s frames=%u mcus=%u errors=%u\n", name, (unsigned)r.frames, (unsigned)r.mcus, (unsigned)r.errors);
	for (int v = 0; v < PV_N; v++) {
		Serial.printf("[pbench] %s | %-24s | %7.2f ms/frame | cycles/MCU %6.0f | speedup %.2fx | ",
		              name, pb_variant_name[v], (double)r.cyc[v] / r.frames / mhz / 1000, (double)r.cyc[v] / r.mcus,
		              r.cyc[v] ? ref / r.cyc[v] : 0.0);
#ifdef HAVE_ESP_NEW_JPEG
		if (v == PV_ESPJPEG)
			Serial.printf("output not comparable (different IDCT and colour)");
		else
#endif
		Serial.printf("bit-exact %u/%u", (unsigned)r.hash_ok[v], (unsigned)r.frames);
		if (r.busy_b[v])
			Serial.printf(" | busy/MCU A=%.0f B=%.0f", (double)r.busy_a[v] / r.mcus, (double)r.busy_b[v] / r.mcus);
		Serial.printf("\n");
	}
}

#if RUN_RSTBENCH
static void run_rstbench(void)
{
	double mhz = getCpuFrequencyMhz();
	Serial.printf("[rst] worker A on core %d, worker B on core %d\n",
	              xPortGetCoreID(), xPortGetCoreID() ? 0 : 1);
	for (int i = 0; i < g_emb_count; i++) {
		if (strncmp(g_emb_files[i].path, "/movie/", 7) != 0) continue;
		RstResult r;
		if (!rst_bench(g_emb_files[i].data, g_emb_files[i].len, &r)) {
			Serial.printf("[rst] %s: no restart intervals, cannot split\n", g_emb_files[i].path + 7);
			continue;
		}
		double one = (double)r.cyc_1core / r.frames, two = (double)r.cyc_2core / r.frames;
		Serial.printf("[rst] %s frames=%u segments/frame=%u mismatch=%u\n",
		              g_emb_files[i].path + 7, (unsigned)r.frames,
		              (unsigned)(r.segs / r.frames), (unsigned)r.mismatch);
		Serial.printf("[rst] %s | 1 core whole frame   | %7.2f ms/frame\n",
		              g_emb_files[i].path + 7, one / mhz / 1000);
		Serial.printf("[rst] %s | 2 cores restart split| %7.2f ms/frame | speedup %.2fx"
		              " | busy A=%.2f ms B=%.2f ms\n",
		              g_emb_files[i].path + 7, two / mhz / 1000, one / two,
		              (double)r.busy_a / r.frames / mhz / 1000,
		              (double)r.busy_b / r.frames / mhz / 1000);
		Serial.printf("[rst] %s | of which jd_prepare  | %7.2f ms/frame over both workers\n",
		              g_emb_files[i].path + 7, (double)r.prep / r.frames / mhz / 1000);
	}
	Serial.printf("[rst] done\n");
}
#endif

static void run_pbench(void)
{
	const uint8_t *img[8];
	size_t il[8];
	int ni = 0;
	pb_init();
	Serial.printf("[pbench] branch A on core %d, branch B on core %d\n", xPortGetCoreID(), xPortGetCoreID() ? 0 : 1);
	for (int i = 0; i < g_emb_count; i++)
		if (strncmp(g_emb_files[i].path, "/image/", 7) == 0 && ni < 8) { img[ni] = g_emb_files[i].data; il[ni] = g_emb_files[i].len; ni++; }
	pbench_set("photos", img, il, ni);
	for (int i = 0; i < g_emb_count; i++)
		if (strncmp(g_emb_files[i].path, "/movie/", 7) == 0) {
			const uint8_t *d = g_emb_files[i].data;
			size_t l = g_emb_files[i].len;
			pbench_set(g_emb_files[i].path + 7, &d, &l, 1);
		}
	Serial.printf("[pbench] done\n");
}
#endif

void setup()
{
	Serial.begin(115200);
	uint32_t t = millis();
	while (!Serial && millis() - t < 3000) delay(10);
	delay(1500);
	Serial.printf("\n#### MIAT HoloCubic reconstruction - %s ####\n",
#if defined(BOARD_WAVESHARE)
	              "Waveshare ESP32-S3-LCD-1.3"
#else
	              "ESP32-S3 mock board"
#endif
	);
	Serial.printf("chip=%s rev=%d cores=%d cpu=%u MHz flash=%u KB psram=%u KB sketch=%u B heap_free=%u B\n",
	              ESP.getChipModel(), ESP.getChipRevision(), ESP.getChipCores(), (unsigned)getCpuFrequencyMhz(),
	              (unsigned)(ESP.getFlashChipSize() / 1024), (unsigned)(ESP.getPsramSize() / 1024),
	              (unsigned)ESP.getSketchSize(), (unsigned)ESP.getFreeHeap());
	Serial.printf("build: %s%s VIRTUAL_TIME=%d\n",
#ifdef HW_ACCEL
	              "G5 = accelerated (HW_ACCEL, C model of the VHDL pixel pipeline)",
#else
	              "G5 = software decoder",
#endif
	              "", VIRTUAL_TIME);
	hal_fw_init();
#if RUN_JBENCH
	run_jbench();
#endif
#ifdef RUN_FASTBENCH
	fast_bench();
	s_done = 1;
	return;
#endif
#if RUN_LEAKBENCH
	leak_bench();
	s_done = 1;
	Serial.printf("\n==== scenario finished ====\nheap free=%u\n", (unsigned)ESP.getFreeHeap());
	return;
#endif
#if RUN_RSTBENCH
	run_rstbench();
	s_done = 1;
	Serial.printf("\n==== scenario finished ====\nheap free=%u\n", (unsigned)ESP.getFreeHeap());
	return;
#endif
#if RUN_PBENCH
	run_pbench();
	s_done = 1;
	Serial.printf("\n==== scenario finished ====\nheap free=%u\n", (unsigned)ESP.getFreeHeap());
	return;
#endif
#ifdef CMP_SERIAL
	cmp_wait();
#endif
	trace_init(emit_trace, NULL, 0);
	rst();                                   /* MIAT: reset state registers */
	s_report_ms = millis();
}

void loop()                                  /* MIAT: while (1) { grafcet0(); } */
{
	if (s_done) { delay(1000); return; }

	uint32_t t0 = cyc_now();
	grafcet0();
	uint32_t dt = cyc_delta(t0, cyc_now());

	/* ---- measurement only, after the scan ---- */
	int in_g5 = x5;
#ifdef HW_ACCEL
	int g5_end = x58;
#else
	int g5_end = x56;
#endif
	stat_add(in_g5 ? &s_scan_dec : &s_scan_ctrl, dt);
	if (x51 && !s_prev51) s_t_dec0 = micros();
	if (g5_end && !s_prev_end) {
		uint32_t d = micros() - s_t_dec0;
		if (g_mode == MODE_MENU) stat_add(&s_dec_menu, d);
		else if (g_app == APP_PICTURE) stat_add(&s_dec_still, d);
		else stat_add(&s_dec_video, d);
	}
	s_prev51 = x51;
	s_prev_end = g5_end;
	hal_fw_advance();
#ifdef CMP_SERIAL
	cmp_tick();
#endif
#ifndef NO_CHECK_WORK
	trace_scan(s_scan++, hal_millis());
#else
	s_scan++;
#endif

#ifdef VID_TIMEBASE
	/* the P5 bench runs a scripted scenario, so the summary below comes only at its end:
	 * report the time base on its own timer so a short run still shows what it did */
	if (millis() - s_vp_ms > 15000) {
		char vp[160];
		vidPaceReport(vp, (int)sizeof vp);
		Serial.printf("%s cpu=%d MHz\n", vp, (int)getCpuFrequencyMhz());
		s_vp_ms = millis();
	}
#endif
#if (defined(BOARD_MOCK) || defined(SCRIPTED_IMU)) && !defined(GIFT_LIVE)
	if (hal_fw_imu_samples() > scenario_last_sample()) {
		print_summary("scenario finished");
		s_done = 1;
	}
#else
	if (millis() - s_report_ms > 15000) {
		print_summary("periodic report");
		s_report_ms = millis();
	}
#endif
}
