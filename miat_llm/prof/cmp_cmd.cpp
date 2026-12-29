/* cmp_cmd.cpp - this project's side of the comparison on the gift cube: the same serial commands as fw/cmp/up_main.cpp.
 *   v <MHz, 0 = A61 decides> <set: 1 whole films, 2 the broken one first> <fps, 0 = as fast as it goes>   play
 *   s                      play, and a tilt to the right every 3 s: [T] = the sensor read that shows it
 *   p                      ten rounds of the six photos, file opened to last pixel sent
 *   l <files>              into the media app, one picture, out again, 10,000 times; then every film of the folder once */
#ifdef CMP_SERIAL
#include <Arduino.h>
#include "esp_heap_caps.h"
#include "../core/miat_sys.h"
#include "../hal/hal.h"
#include "../fw/src/qmi8658.h"
#ifdef PANEL_CHECK
#include "../fw/cmp/panel_check.h"
#endif
void hal_sense_start(void);
uint32_t hal_sense_stats(uint32_t *mean, uint32_t *lo, uint32_t *hi);
extern "C" {
int g_fix_mhz, g_movie_set = 1, g_cmp_tilt, g_cmp_mute;
uint32_t g_vid_fps = 20, g_cmp_us;
uint32_t hal_cmp_us(void) { return micros(); }
}
uint32_t hal_fw_strip_bytes(void);
#define FREE() ((unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT))
#define BLOCK() ((unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT))

static bool decode(void)
{
	parseHeader();
	if (!f_hdr_ok) return false;
	do { entropyDecode(); if (!f_ent_ok) return false; inverseDct(); colorConvert(); pushBlock(); } while (f_mcu_left);
	return true;
}
static bool one_picture(void)
{
	for (int i = 0; i < 40; i++) { extractFrame(); if (f_frame_ready) return decode(); if (f_eof) return false; }
	return false;
}

static void photos(void)
{
	g_app = APP_PICTURE; g_cmp_mute = 1; appEnter(); g_cmp_mute = 0;
	for (int i = 0; i < 60; i++) {
		g_cmp_mute = 1;
		selectNextImage();
		const uint32_t t = micros();
		loadImage();
		const bool ok = decode();
		hal_lcd_wait();
		const uint32_t us = micros() - t;
		g_cmp_mute = 0;
		hal_log("[P] %s %.2f %d", g_jpg_tag, us / 1000.0, ok ? 0 : 1);
	}
	hal_log("[P] done, free internal %u B, largest block %u B", FREE(), BLOCK());
}

static void visits(void)
{
	uint8_t seen[1000] = { 0 };
	g_app = APP_MEDIA; g_cmp_mute = 1;
	appEnter(); openVideo(); one_picture(); appExit(); decode();      /* decode(): the menu card, after which the memory is given back */
	const unsigned f0 = FREE();
	uint32_t bad = 0, t = millis();
	for (int v = 0; v < 10000; v++) { appEnter(); openVideo(); if (!one_picture()) bad++; appExit(); if (v % 10 == 9) decode(); if (v % 500 == 0) delay(1); if (v % 1000 == 999) Serial.printf("visit %d, %u ms, free %u B\n", v + 1, (unsigned)(millis() - t), FREE()); }
	t = millis() - t;
	decode();
	const unsigned f1 = FREE();
	appEnter();
	int films = 0;
	uint32_t worst = 0;
	for (int i = 0; i < g_movie_set; i++) {
		const uint32_t a = micros();
		openVideo();
		const uint32_t b = micros() - a;
		if (b > worst) worst = b;
		int k = -1;
		if (one_picture() && sscanf(g_jpg_tag, "clip_%d", &k) == 1 && k >= 0 && k < 1000 && !seen[k]) { seen[k] = 1; films++; }
	}
	appExit();
	g_cmp_mute = 0;
	hal_log("[L] ours, %d files: 10000 visits in %.1f s, pictures not shown %u, free %u -> %u B (change %d B)", g_movie_set, t / 1000.0, (unsigned)bad, f0, f1, (int)f1 - (int)f0);
	hal_log("[L] ours: one step right per film shows %d different films of %d; longest search for the next one %.2f ms", films, g_movie_set, worst / 1000.0);
	hal_log("[L] done");
}

void cmp_wait(void)                                         /* returns when a play command has come */
{
	static char b[32]; int n = 0;
	/* no external memory, as in fw/cmp/up_main.cpp: neither program may put anything there */
	for (size_t n; (n = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)) >= 64;) if (!heap_caps_malloc(n, MALLOC_CAP_SPIRAM)) break;
	qmi8658_init(47, 48, 0x6B);
	hal_sense_start();
	hal_log("[U] this project's program on the cube, PSRAM free %u B, free internal %u B, largest block %u B", (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), FREE(), BLOCK());
	hal_log("[U] ready");
	for (;;) {
		if (!Serial.available()) { delay(5); continue; }
		const char c = (char)Serial.read();
		if (c != '\n') { if (n < 31) b[n++] = c; continue; }
		b[n] = 0; n = 0;
		int a1 = 0, a2 = 1, a3 = 20;
		if (b[0] == 'v' && sscanf(b + 1, "%d %d %d", &a1, &a2, &a3) >= 1) { g_fix_mhz = a1; g_movie_set = a2; g_vid_fps = (uint32_t)a3; if (a1) hal_cpu_freq(a1); return; }
		if (b[0] == 's') { g_cmp_tilt = 1; return; }
		if (b[0] == 'p') photos();
		if (b[0] == 'l' && sscanf(b + 1, "%d", &a1) == 1) { g_movie_set = a1; visits(); }
	}
}

void cmp_tick(void)
{
	static uint32_t last;
#ifdef PANEL_CHECK
	if (Serial.available() && Serial.read() == 'r') { delay(100); panel_check(); for (;;) delay(1000); }
#endif
	if (millis() - last < 5000) return;
	last = millis();
	uint32_t mean, lo, hi; const uint32_t n = hal_sense_stats(&mean, &lo, &hi);
	hal_log("[J] sensor read %u times, every %.2f ms, shortest %.2f, longest %.2f", (unsigned)n, mean / 1000.0, lo / 1000.0, hi / 1000.0);
	hal_log("[M] free internal %u B, largest block %u B, sent %u KB, %d MHz %d C", FREE(), BLOCK(), (unsigned)(hal_fw_strip_bytes() / 1024), hal_cpu_freq_get(), hal_temp_c());
}
#endif
