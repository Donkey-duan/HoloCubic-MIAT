/* hal_pc.c - HAL for the PC simulation.
 *  time    : virtual clock, advanced by hal_pc_advance() after every scan
 *  IMU     : scenario.c (deterministic tilt script keyed to the sample index)
 *  storage : a folder on disk plays the SD card (data/sd/image, data/sd/movie)
 *  LCD     : 240x240 RGB565 frame buffer; finished images are saved as PPM
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <dirent.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#define MKDIR(p) mkdir(p, 0777)
#endif
#include "hal.h"
#include "hal_pc.h"
#include "../core/scenario.h"
#include "../jpeg/tjpgd.h"
#include "pixhash.h"

static char s_root[260], s_out[260], s_fs[280];
static uint64_t s_now_us;
static uint32_t s_scan_us = 50;
static uint32_t s_imu_n;
static uint16_t s_fb[240 * 240];
static int s_backlight, s_cpu = 240, s_snap, s_snap_max = 80;
static FILE *s_files[8];
#define NCARD 3
static uint8_t s_card[NCARD][32768];
static size_t s_card_len[NCARD];
static FILE *s_log, *s_frames;
static uint32_t s_pix_hash = PIXHASH_INIT, s_nframes;

void hal_pc_setup(const char *sd_root, const char *out_dir, uint32_t scan_us)
{
	char p[320];
	int i;
	FILE *f;
	strncpy(s_root, sd_root, sizeof s_root - 1);
	strncpy(s_out, out_dir, sizeof s_out - 1);
	s_scan_us = scan_us;
	for (i = 0; i < NCARD; i++) {
		snprintf(p, sizeof p, "%s/system/menu_%d.jpg", s_root, i);
		f = fopen(p, "rb");
		if (f) { s_card_len[i] = fread(s_card[i], 1, sizeof s_card[i], f); fclose(f); }
	}
	snprintf(p, sizeof p, "%s/events.log", s_out);
	s_log = fopen(p, "w");
	snprintf(p, sizeof p, "%s/frames.csv", s_out);
	s_frames = fopen(p, "w");
	if (s_frames) fprintf(s_frames, "frame,t_ms,tag,stream_hash\n");
	/* writable flash of the gift build: <out>/fs, emptied at every start */
	snprintf(s_fs, sizeof s_fs, "%s/fs", s_out);
	MKDIR(s_fs);
	snprintf(p, sizeof p, "%s/gift", s_fs);
	MKDIR(p);
	{
		DIR *d = opendir(p);
		struct dirent *e;
		char q[700];
		while (d && (e = readdir(d)) != NULL) {
			if (e->d_name[0] == '.') continue;
			snprintf(q, sizeof q, "%s/%s", p, e->d_name);
			remove(q);
		}
		if (d) closedir(d);
		snprintf(q, sizeof q, "%s/kv_emoji.bin", s_fs); remove(q);
		snprintf(q, sizeof q, "%s/kv_chat.bin", s_fs); remove(q);
	}
}

/* "/gift/..." is the writable store, everything else the read-only SD folder */
static void map_path(char *out, size_t n, const char *path)
{
	if (strncmp(path, "/gift", 5) == 0) snprintf(out, n, "%s%s", s_fs, path);
	else snprintf(out, n, "%s%s", s_root, path);
}

void hal_pc_advance(void)
{
	s_now_us += s_scan_us;
}
uint32_t hal_pc_imu_samples(void) { return s_imu_n; }
uint32_t hal_pc_pix_hash(void) { return s_pix_hash; }
uint32_t hal_pc_frames(void) { return s_nframes; }
void hal_pc_close(void) { if (s_frames) fclose(s_frames); if (s_log) fclose(s_log); s_frames = s_log = NULL; }
uint64_t hal_pc_now_us(void) { return s_now_us; }

uint32_t hal_millis(void) { return (uint32_t)(s_now_us / 1000u); }


int hal_imu_read(int16_t acc[3], int16_t gyr[3])
{
	const char *lab;
	s_imu_n++;
	scenario_accel(s_imu_n, acc);
	gyr[0] = gyr[1] = gyr[2] = 0;
	lab = scenario_label(s_imu_n);
	if (lab) hal_log("[IMU] sample %u: %s", s_imu_n, lab);
	return 0;
}

static int cmp_name(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

static int has_ext(const char *nm, const char *ext)
{
	size_t l = strlen(nm), e = ext ? strlen(ext) : 0;
	return !ext || (l > e && strcmp(nm + l - e, ext) == 0);
}

int hal_storage_list(const char *dir, char names[][HAL_NAME_LEN], int max) { return hal_storage_list_ext(dir, NULL, names, max); }

/* every entry is looked at, so a folder full of one kind cannot hide the other (review I3) */
int hal_storage_list_ext(const char *dir, const char *ext, char names[][HAL_NAME_LEN], int max)
{
	char p[300];
	DIR *d;
	struct dirent *e;
	int n = 0;
	map_path(p, sizeof p, dir);
	d = opendir(p);
	if (!d) return 0;
	while ((e = readdir(d)) != NULL && n < max) {
		if (e->d_name[0] == '.' || !has_ext(e->d_name, ext)) continue;
		snprintf(names[n], HAL_NAME_LEN, "%.*s", HAL_NAME_LEN - 1, e->d_name);
		n++;
	}
	closedir(d);
	qsort(names, (size_t)n, HAL_NAME_LEN, cmp_name);
	return n;
}

#ifdef FAST_PATH
/* one pass, two candidates: the nearest name past `from`, and the far end in case there is none */
static int step_better(const char *nm, const char *from, int step, char near_[HAL_NAME_LEN], char far_[HAL_NAME_LEN])
{
	if ((!from[0] || strcmp(nm, from) * step > 0) && (!near_[0] || strcmp(nm, near_) * step < 0)) snprintf(near_, HAL_NAME_LEN, "%s", nm);
	if (!far_[0] || strcmp(nm, far_) * step < 0) snprintf(far_, HAL_NAME_LEN, "%s", nm);
	return 1;
}
int hal_storage_step(const char *dir, const char *e1, const char *e2, const char *from, int step, char out[HAL_NAME_LEN])
{
	char p[300], a[HAL_NAME_LEN] = "", b[HAL_NAME_LEN] = "";
	struct dirent *e;
	int n = 0;
	DIR *d;
	map_path(p, sizeof p, dir);
	d = opendir(p);
	if (!d) return 0;
	while ((e = readdir(d)) != NULL)
		if (e->d_name[0] != '.' && strlen(e->d_name) < HAL_NAME_LEN && (has_ext(e->d_name, e1) || has_ext(e->d_name, e2)))
			n += step_better(e->d_name, from, step, a, b);
	closedir(d);
	if (n) snprintf(out, HAL_NAME_LEN, "%s", a[0] ? a : b);
	return n;
}

static uint16_t s_strip[240 * 16] __attribute__((aligned(16)));
long g_strip_px;                                     /* pixels sent since the start (the tests read it) */
uint16_t *hal_lcd_band(void) { return s_strip; }
int hal_lcd_acquire(void) { return 1; }
void *hal_work_alloc(size_t n) { return malloc(n); }
void hal_work_free(void *p) { free(p); }
void hal_lcd_release(void) {}
void hal_lcd_band_send(int y, int x0, int x1)
{
	for (int j = 0; j < 16; j++)
		for (int i = x0; i < x1; i++) {
			uint16_t v = s_strip[j * 240 + i];
			s_fb[(y + j) * 240 + i] = (uint16_t)(v >> 8 | v << 8);
			g_strip_px++;
		}
	if (x0 < x1) memset(s_strip, 0xA5, sizeof s_strip);  /* the real strip goes to the DMA: nothing may count on its content */
}
#endif

long hal_file_load(const char *path, uint8_t *buf, long max)
{
	char p[300];
	FILE *f;
	long n;
	map_path(p, sizeof p, path);
	f = fopen(p, "rb");
	if (!f) return -1;
	n = (long)fread(buf, 1, (size_t)max, f);
	fclose(f);
	return n;
}

int hal_file_open(const char *path)
{
	char p[300];
	int h;
	for (h = 0; h < 8 && s_files[h]; h++) ;
	if (h == 8) return -1;
	map_path(p, sizeof p, path);
	s_files[h] = fopen(p, "rb");
	return s_files[h] ? h : -1;
}

int hal_file_read(int h, uint8_t *buf, int n)
{
	if (h < 0 || h >= 8 || !s_files[h]) return -1;
	return (int)fread(buf, 1, (size_t)n, s_files[h]);
}

void hal_file_close(int h)
{
	if (h >= 0 && h < 8 && s_files[h]) { fclose(s_files[h]); s_files[h] = NULL; }
}

/* the PC has no DMA: the queued pair is the blocking push, so every hash stays as it is */
void hal_lcd_wait(void) {}

void hal_lcd_push(int x, int y, int w, int h, const uint16_t *px)
{
	int i, j;
	s_pix_hash = pixhash_block(s_pix_hash, x, y, w, h, px);
	for (j = 0; j < h; j++)
		for (i = 0; i < w; i++)
			if (x + i < 240 && y + j < 240) s_fb[(y + j) * 240 + x + i] = px[j * w + i];
}

void hal_lcd_push_async(int x, int y, int w, int h, const uint16_t *px) { hal_lcd_push(x, y, w, h, px); }

void hal_pc_save_fb(const char *fn)
{
	FILE *f = fopen(fn, "wb");
	int i;
	if (!f) return;
	fprintf(f, "P6\n240 240\n255\n");
	for (i = 0; i < 240 * 240; i++) {
		uint16_t v = s_fb[i];
		unsigned char rgb[3] = { (unsigned char)((v >> 8) & 0xF8), (unsigned char)((v >> 3) & 0xFC), (unsigned char)((v << 3) & 0xF8) };
		fwrite(rgb, 1, 3, f);
	}
	fclose(f);
}

void hal_lcd_frame_done(const char *tag)
{
	char p[400];
	static char last_tag[64];
	static int same;
#ifdef FB_HASH                              /* what the panel shows, however it got there (tests/test_fastpath.py) */
	s_pix_hash = pixhash_block(0, 0, 0, 240, 240, s_fb);
#endif
	if (s_frames) fprintf(s_frames, "%u,%u,%s,%08X\n", s_nframes, hal_millis(), tag, s_pix_hash);
	s_nframes++;
	same = strcmp(last_tag, tag) == 0 ? same + 1 : 0;
	strncpy(last_tag, tag, sizeof last_tag - 1);
	/* keep every still image and the first two frames of each video run */
	if (s_snap < s_snap_max && same < 2) {
		snprintf(p, sizeof p, "%s/snap_%03d_%07ums_%s.ppm", s_out, s_snap, hal_millis(), tag);
		hal_pc_save_fb(p);
		s_snap++;
	}
}

void hal_backlight(uint8_t percent)
{
	if (percent != s_backlight) hal_log("[HAL] backlight %u%%", percent);
	s_backlight = percent;
}

void hal_cpu_freq(int mhz)
{
	if (mhz != s_cpu) hal_log("[HAL] cpu %d MHz", mhz);
	s_cpu = mhz;
}

int hal_cpu_freq_get(void) { return s_cpu; }
/* the PC has no chip sensor: a fixed mild temperature, overridable for the tests */
int hal_temp_c(void) { const char *e = getenv("SIM_TEMP_C"); return e ? atoi(e) : 40; }

const uint8_t *hal_menu_card(int app, size_t *len)
{
	if (app < 0 || app >= NCARD || s_card_len[app] == 0) return NULL;
	*len = s_card_len[app];
	return s_card[app];
}

void hal_log(const char *fmt, ...)
{
	char b[300];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	printf("%8.3f s  %s\n", (double)s_now_us / 1e6, b);
	if (s_log) fprintf(s_log, "%8.3f s  %s\n", (double)s_now_us / 1e6, b);
}


