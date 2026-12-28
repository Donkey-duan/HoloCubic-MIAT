/* main_sim.c - PC simulation of the synthesized controller (MIAT step 6).
 * usage: sim <sd_root> <out_dir> [scan_us]
 * The structure is the MIAT one: rst(); while (1) { grafcet0(); }
 * plus the simulation clock and the state-register trace after each scan.
 */
#include <stdio.h>
#include <stdlib.h>
#include "../core/miat_sys.h"
#include "../core/trace.h"
#include "../core/scenario.h"
#include "../core/hw_accel.h"
#include "../hal/hal.h"
#include "../hal/hal_pc.h"

extern uint64_t g_prof[6];
extern uint32_t g_dropped_frames;
static FILE *s_tr, *s_csv;
static void emit_trace(const char *l) { fprintf(s_tr, "%s\n", l); }
static void emit_csv(const char *l) { fprintf(s_csv, "%s\n", l); }

int main(int argc, char **argv)
{
	char p[300];
	uint32_t scan = 0, scan_us = argc > 3 ? (uint32_t)atoi(argv[3]) : 50;
	double tot;
	if (argc < 3) { fprintf(stderr, "usage: sim <sd_root> <out_dir> [scan_us]\n"); return 2; }
	hal_pc_setup(argv[1], argv[2], scan_us);
	snprintf(p, sizeof p, "%s/trace.txt", argv[2]); s_tr = fopen(p, "w");
	snprintf(p, sizeof p, "%s/trace_first.csv", argv[2]); s_csv = fopen(p, "w");
	trace_init(emit_trace, emit_csv, 600);

	rst();
	while (hal_pc_imu_samples() <= scenario_last_sample() && scan < 50000000u) {
		grafcet0();                                   /* one scan cycle */
		hal_pc_advance();
		trace_scan(scan++, hal_millis());
	}

	tot = (double)(g_prof[1] + g_prof[2] + g_prof[3] + g_prof[4] + g_prof[5]);
	printf("\n==== summary ====\n");
	printf("scans=%u virtual_time=%.3f s imu_samples=%u gestures=%u\n", scan, hal_pc_now_us() / 1e6,
	       hal_pc_imu_samples(), g_stats.gestures);
#ifdef VID_TIMEBASE
	{ char vp[160]; vidPaceReport(vp, (int)sizeof vp); printf("%s\n", vp); }
#endif
	printf("images=%u video_frames=%u mcus=%u decode_errors=%u dropped_frames=%u\n", g_stats.images,
	       g_stats.frames, g_stats.mcus, g_stats.decode_errors, g_dropped_frames);
	printf("register_changes=%u trace_hash=%08X\n", trace_transitions(), trace_hash());
	printf("frames_drawn=%u pixel_stream_hash=%08X\n", hal_pc_frames(), hal_pc_pix_hash());
	printf("final: mode=%s app=%d active G0 x0..x6 = %d%d%d%d%d%d%d\n", g_mode == MODE_MENU ? "MENU" : "APP",
	       g_app, x0, x1, x2, x3, x4, x5, x6);
	if (tot > 0)
		printf("decoder ticks: A51=%.1f%% A52=%.1f%% A53=%.1f%% A54=%.1f%% A55=%.1f%% HW-wait=%.1f%%\n",
		       100 * g_prof[0] / (tot + g_prof[0]), 100 * g_prof[1] / tot, 100 * g_prof[2] / tot,
		       100 * g_prof[3] / tot, 100 * g_prof[4] / tot, 100 * g_prof[5] / tot);
#ifdef HW_ACCEL
	printf("accelerator clocks total=%llu (%.1f per MCU)\n", (unsigned long long)hw_pp_clocks_total(),
	       g_stats.mcus ? (double)hw_pp_clocks_total() / g_stats.mcus : 0.0);
#endif
	fclose(s_tr); fclose(s_csv);
	hal_pc_close();
	return 0;
}
