/* hal_cube.cpp - platform layer of the comparison on the gift cube (Waveshare ESP32-S3-LCD-1.3, 12/27).
 * hal_k10.cpp with this board's panel, sensor and backlight; everything else, the gesture trace of
 * CMP_K10_TRACE and the [CMP] report included, is the same text, so the arms run under the same conditions.
 *   display  ST7789 240x240, SPI 40 MHz (the maker's setting), blocking push, prism orientation
 *   motion   with CMP_K10_TRACE the oracle's navigation trace (the measurement always uses it)
 *   storage  the test media embedded in flash */
#include <Arduino.h>
#include <stdarg.h>
#include <string.h>
#include "../hal.h"
#include "../k10/files_gen.h"
#include "../k10/st7789.h"

static int s_init, s_imu_ok;

/* The application's setup() / loop() have C linkage (symbols "setup" / "loop"); the Arduino core
 * calls the C++ functions of the same names, defined at the end of this file. */
extern "C" void app_setup(void) __asm__("setup");
extern "C" void app_loop(void) __asm__("loop");
static uint32_t s_frames, s_report_ms;

#ifdef CMP_K10_TRACE
static const struct { uint32_t t; int16_t a[3]; } s_trace[] = {
	{0, {0, 0, 16384}}, {2000, {0, 10000, 12978}}, {2200, {0, 0, 16384}}, {4000, {0, -10000, 12978}},
	{4200, {0, 0, 16384}}, {8000, {10000, 0, 12978}}, {8700, {0, 0, 16384}}, {21000, {-10000, 0, 12978}},
	{21700, {0, 0, 16384}}, {23000, {0, 10000, 12978}}, {23200, {0, 0, 16384}}, {25000, {10000, 0, 12978}},
	{25700, {0, 0, 16384}}};
static uint32_t s_t0;
#endif

static void board_init(void)
{
	if (s_init) return;
	s_init = 1;
	Serial.begin(115200);
	ledcSetup(1, 30000, 8); ledcAttachPin(20, 1); ledcWrite(1, 160);
	s_imu_ok = 0;                            /* the trace stands in for the sensor */
	st7789_init(40, 41, 39, 38, 42, 40000000, 0x90, 1, 0, 80);
	st7789_fill(0x0000);
	Serial.printf("[CMP] board cube\n");
#ifdef CMP_K10_TRACE
	s_t0 = millis();
	Serial.printf("[CMP] gesture trace replaces the accelerometer\n");
#endif
}

uint32_t hal_millis(void) { board_init(); return millis(); }

void hal_log(const char *fmt, ...)
{
	char b[200];
	va_list ap;
	board_init();
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	Serial.printf("%8.3f s  %s\n", millis() / 1000.0, b);
}

int hal_imu_read(int16_t acc[3], int16_t gyr[3])
{
	board_init();
#ifdef CMP_K10_TRACE
	{
		uint32_t t = millis() - s_t0;
		int i = 0, n = (int)(sizeof s_trace / sizeof s_trace[0]);
		while (i + 1 < n && s_trace[i + 1].t <= t) i++;
		acc[0] = s_trace[i].a[0]; acc[1] = s_trace[i].a[1]; acc[2] = s_trace[i].a[2];
		gyr[0] = gyr[1] = gyr[2] = 0;
		return 0;
	}
#endif
	(void)acc; (void)gyr;
	return -1;
}

/* ---------------------------------------------------------------- storage */
typedef struct { const uint8_t *p; size_t len, pos; int used; } EmbHandle;
static EmbHandle s_eh[4];

static const EmbFile *emb_find(const char *path)
{
	for (int i = 0; i < g_emb_count; i++)
		if (strcmp(g_emb_files[i].path, path) == 0) return &g_emb_files[i];
	return NULL;
}

int hal_storage_list(const char *dir, char names[][HAL_NAME_LEN], int max)
{
	size_t dl = strlen(dir);
	int n = 0;
	for (int i = 0; i < g_emb_count && n < max; i++) {
		const char *p = g_emb_files[i].path;
		if (strncmp(p, dir, dl) == 0 && p[dl] == '/' && !strchr(p + dl + 1, '/')) {
			snprintf(names[n], HAL_NAME_LEN, "%s", p + dl + 1);
			n++;
		}
	}
	return n;   /* the table is generated in sorted order */
}

long hal_file_load(const char *path, uint8_t *buf, long max)
{
	const EmbFile *e = emb_find(path);
	if (!e) return -1;
	long n = (long)e->len < max ? (long)e->len : max;
	memcpy(buf, e->data, n);
	return n;
}

int hal_file_open(const char *path)
{
	const EmbFile *e = emb_find(path);
	int h;
	if (!e) return -1;
	for (h = 0; h < 4 && s_eh[h].used; h++) ;
	if (h == 4) return -1;
	s_eh[h].p = e->data; s_eh[h].len = e->len; s_eh[h].pos = 0; s_eh[h].used = 1;
	return h;
}

int hal_file_read(int h, uint8_t *buf, int n)
{
	if (h < 0 || h >= 4 || !s_eh[h].used || n <= 0) return 0;
	EmbHandle *e = &s_eh[h];
	if ((size_t)n > e->len - e->pos) n = (int)(e->len - e->pos);
	memcpy(buf, e->p + e->pos, n);
	e->pos += n;
	return n;
}

void hal_file_close(int h)
{
	if (h >= 0 && h < 4) s_eh[h].used = 0;
}

const uint8_t *hal_menu_card(int app, size_t *len)
{
	char p[32];
	snprintf(p, sizeof p, "/system/menu_%d.jpg", app);
	const EmbFile *e = emb_find(p);
	if (!e) return NULL;
	*len = e->len;
	return e->data;
}

/* ---------------------------------------------------------------- display */
void hal_lcd_push(int x, int y, int w, int h, const uint16_t *px)
{
	board_init();
	st7789_push(x, y, w, h, px);
}

void hal_lcd_frame_done(const char *tag)
{
	uint32_t now = millis();
	(void)tag;
	s_frames++;
	if (now - s_report_ms >= 10000) {
		s_report_ms = now;
		Serial.printf("[CMP] frames=%u t=%u heap_min=%u\n", (unsigned)s_frames, (unsigned)now,
		              (unsigned)ESP.getMinFreeHeap());
	}
}

void hal_backlight(uint8_t percent) { board_init(); ledcWrite(1, percent * 160u / 100u); }

/* ---------------------------------------------------------------- power */
void hal_cpu_freq(int mhz)
{
	if (mhz != (int)getCpuFrequencyMhz()) {
		Serial.flush();
		setCpuFrequencyMhz(mhz);
	}
}

int hal_cpu_freq_get(void) { return (int)getCpuFrequencyMhz(); }

/* ---------------------------------------------------------------- Arduino entry points */
void setup() { board_init(); app_setup(); }
void loop() { app_loop(); }
