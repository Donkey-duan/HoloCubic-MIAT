/* hal_neutral.c - PC platform used to test every implementation the same way.
 *
 * Time is virtual: it moves 50 us each time loop() returns and 10 us on every
 * hal_millis() call (so a program that waits on hal_millis() still advances).
 * The motion sensor replays a scenario file; storage is a folder; the display is a
 * 240x240 frame buffer whose FNV-1a hash is logged at every hal_lcd_frame_done().
 * Everything observable is written as one JSON object per line to the events file.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <dirent.h>
#include <sys/stat.h>
#include "hal.h"
#include "hal_neutral.h"

#define FB_W 240
#define FB_H 240
#define MAX_ROWS 200000
#define MAX_OPEN 8

static uint64_t s_us;
static char s_root[512];
static FILE *s_ev;
static int s_fail_imu;
static uint16_t s_fb[FB_W * FB_H];
static int s_mhz = 240;
static struct { uint32_t t; int16_t v[6]; } *s_rows;
static int s_nrows;
static FILE *s_fh[MAX_OPEN];
static uint8_t *s_card[16];

static void ev_str(const char *k, const char *v)   /* JSON string, escaped */
{
	fprintf(s_ev, ",\"%s\":\"", k);
	for (; *v; v++) {
		if (*v == '"' || *v == '\\') fprintf(s_ev, "\\%c", *v);
		else if ((unsigned char)*v < 0x20) fprintf(s_ev, "\\u%04x", *v);
		else fputc(*v, s_ev);
	}
	fputc('"', s_ev);
}

static void ev_begin(const char *ev) { fprintf(s_ev, "{\"t\":%u,\"ev\":\"%s\"", (unsigned)(s_us / 1000), ev); }
static void ev_end(void) { fputs("}\n", s_ev); }

void hn_event_raw(const char *json_line)
{
	fputs(json_line, s_ev);
	fputc('\n', s_ev);
	fflush(s_ev);
}

int hn_setup(const char *sd_root, const char *scenario, const char *events, int fail_imu)
{
	char line[256];
	FILE *f;
	snprintf(s_root, sizeof s_root, "%s", sd_root);
	s_fail_imu = fail_imu;
	s_ev = fopen(events, "w");
	if (!s_ev) return -1;
	s_rows = calloc(MAX_ROWS, sizeof *s_rows);
	f = fopen(scenario, "r");
	if (!f || !s_rows) return -1;
	while (fgets(line, sizeof line, f) && s_nrows < MAX_ROWS) {
		int t, v[6];
		if (sscanf(line, "%d,%d,%d,%d,%d,%d,%d", &t, &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 7) {
			s_rows[s_nrows].t = (uint32_t)t;
			for (int i = 0; i < 6; i++) s_rows[s_nrows].v[i] = (int16_t)v[i];
			s_nrows++;
		}
	}
	fclose(f);
	return 0;
}

uint32_t hn_scenario_end_ms(void) { return s_nrows ? s_rows[s_nrows - 1].t : 0; }
uint64_t hn_now_us(void) { return s_us; }
void hn_loop_returned(void) { s_us += 50; }
void hn_finish(const char *ev)
{
	ev_begin(ev);
	ev_end();
	fflush(s_ev);
}

/* ---------------------------------------------------------------- time */
uint32_t hal_millis(void)
{
	s_us += 10;
	return (uint32_t)(s_us / 1000);
}

/* ---------------------------------------------------------------- motion */
int hal_imu_read(int16_t acc[3], int16_t gyr[3])
{
	uint32_t now = (uint32_t)(s_us / 1000);
	int i, k = -1;
	if (s_fail_imu) return -1;
	for (i = 0; i < s_nrows && s_rows[i].t <= now; i++) k = i;
	for (i = 0; i < 3; i++) {
		acc[i] = k >= 0 ? s_rows[k].v[i] : (i == 2 ? 16384 : 0);
		gyr[i] = k >= 0 ? s_rows[k].v[3 + i] : 0;
	}
	return 0;
}

/* ---------------------------------------------------------------- storage */
static void full_path(const char *path, char *out, size_t n) { snprintf(out, n, "%s%s", s_root, path); }

static int cmp_name(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

int hal_storage_list(const char *dir, char names[][HAL_NAME_LEN], int max)
{
	char p[600], q[1024];
	DIR *d;
	struct dirent *e;
	struct stat st;
	int n = 0;
	full_path(dir, p, sizeof p);
	d = opendir(p);
	if (!d) return 0;
	while ((e = readdir(d)) != NULL && n < max) {
		snprintf(q, sizeof q, "%s/%s", p, e->d_name);
		if (stat(q, &st) == 0 && S_ISREG(st.st_mode) && strlen(e->d_name) < HAL_NAME_LEN) {
			strcpy(names[n], e->d_name);
			n++;
		}
	}
	closedir(d);
	qsort(names, (size_t)n, HAL_NAME_LEN, cmp_name);
	return n;
}

long hal_file_load(const char *path, uint8_t *buf, long max)
{
	char p[600];
	long n;
	FILE *f;
	full_path(path, p, sizeof p);
	ev_begin("open"); ev_str("path", path); ev_end();
	f = fopen(p, "rb");
	if (!f) return -1;
	n = (long)fread(buf, 1, (size_t)max, f);
	fclose(f);
	return n;
}

int hal_file_open(const char *path)
{
	char p[600];
	int h;
	full_path(path, p, sizeof p);
	ev_begin("open"); ev_str("path", path); ev_end();
	for (h = 0; h < MAX_OPEN; h++)
		if (!s_fh[h]) {
			s_fh[h] = fopen(p, "rb");
			return s_fh[h] ? h : -1;
		}
	return -1;
}

int hal_file_read(int h, uint8_t *buf, int n)
{
	if (h < 0 || h >= MAX_OPEN || !s_fh[h] || n <= 0) return 0;
	return (int)fread(buf, 1, (size_t)n, s_fh[h]);
}

void hal_file_close(int h)
{
	if (h >= 0 && h < MAX_OPEN && s_fh[h]) {
		fclose(s_fh[h]);
		s_fh[h] = NULL;
	}
}

/* ---------------------------------------------------------------- display */
void hal_lcd_push(int x, int y, int w, int h, const uint16_t *px)
{
	for (int r = 0; r < h; r++)
		for (int c = 0; c < w; c++) {
			int X = x + c, Y = y + r;
			if (X >= 0 && X < FB_W && Y >= 0 && Y < FB_H) s_fb[Y * FB_W + X] = px[r * w + c];
		}
}

void hal_lcd_frame_done(const char *tag)
{
	uint32_t h = 2166136261u;
	char hex[9];
	for (int i = 0; i < FB_W * FB_H; i++) {
		h = (h ^ (s_fb[i] & 0xFF)) * 16777619u;
		h = (h ^ (s_fb[i] >> 8)) * 16777619u;
	}
	snprintf(hex, sizeof hex, "%08X", (unsigned)h);
	ev_begin("frame"); ev_str("tag", tag ? tag : ""); ev_str("hash", hex); ev_end();
}

void hal_backlight(uint8_t percent)
{
	ev_begin("backlight"); fprintf(s_ev, ",\"pct\":%u", percent); ev_end();
}

/* ---------------------------------------------------------------- power */
void hal_cpu_freq(int mhz)
{
	if (mhz == s_mhz) return;
	s_mhz = mhz;
	ev_begin("cpu"); fprintf(s_ev, ",\"mhz\":%d", mhz); ev_end();
}

int hal_cpu_freq_get(void) { return s_mhz; }

/* ---------------------------------------------------------------- system */
const uint8_t *hal_menu_card(int app, size_t *len)
{
	char p[64];
	long n;
	if (app < 0 || app >= 16) return NULL;
	snprintf(p, sizeof p, "/system/menu_%d.jpg", app);
	if (!s_card[app]) {
		s_card[app] = malloc(65536);
		if (!s_card[app]) return NULL;
	}
	n = hal_file_load(p, s_card[app], 65536);
	if (n <= 0) return NULL;
	*len = (size_t)n;
	return s_card[app];
}

void hal_log(const char *fmt, ...)
{
	char msg[512];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(msg, sizeof msg, fmt, ap);
	va_end(ap);
	ev_begin("log"); ev_str("msg", msg); ev_end();
}
