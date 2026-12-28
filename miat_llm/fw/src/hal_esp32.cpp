/* hal_esp32.cpp - HAL of the reconstructed HoloCubic system on the ESP32-S3.
 *
 *  BOARD_MOCK      any ESP32-S3 board (lab DevKit): files embedded in flash,
 *                  scripted IMU (core/scenario.c), LCD = pixel-stream hash only.
 *  BOARD_WAVESHARE Waveshare ESP32-S3-LCD-1.3 (HoloCubic-style kit): ST7789 LCD,
 *                  QMI8658 IMU, SD card (falls back to the embedded files).
 *  BOARD_K10       DFRobot UNIHIKER K10 (lab demo board): ILI9341 240x320 LCD (240x240 image
 *                  centred), SC7A20H accelerometer, files embedded in flash (fw/k10/k10_io.cpp).
 *  VIRTUAL_TIME=1  hal_millis() = 50 us per scan, identical to the PC simulation,
 *                  so the state-register trace hash must match the PC run.
 */
#include <Arduino.h>
#include <stdarg.h>
#include <string.h>
#include <sys/time.h>
#include "../../hal/hal.h"
#include "../../hal/pixhash.h"
#include "../../core/scenario.h"
#include "files_gen.h"
#include "hal_fw.h"
#if defined(BOARD_WAVESHARE)
#include <FS.h>
#include <SD_MMC.h>
#include "st7789.h"
#include "qmi8658.h"
#endif

#ifndef VIRTUAL_TIME
#define VIRTUAL_TIME 0
#endif
#if defined(BOARD_MOCK) || defined(SCRIPTED_IMU)
#define USE_SCENARIO 1
#else
#define USE_SCENARIO 0
#endif

/* ------------------------------------------------------------------ time */
static uint64_t s_vt_us;
void hal_fw_advance(void) { s_vt_us += 50; }
uint32_t hal_millis(void)
{
#if VIRTUAL_TIME
	return (uint32_t)(s_vt_us / 1000u);
#else
	return millis();
#endif
}

/* ------------------------------------------------------------------- log */
void hal_log(const char *fmt, ...)
{
	char b[200];
	va_list ap;
#ifdef CMP_SERIAL
	if (g_cmp_mute) return;
#endif
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	Serial.printf("%8.3f s  %s\n", hal_millis() / 1000.0, b);
}

/* ------------------------------------------------------------------- IMU */
static uint32_t s_imu_n, s_imu_prev_us, s_gap_max, s_gap_n;

static uint64_t s_gap_sum;
static uint32_t s_gap_win_max, s_gap_late;   /* since the last report; gaps over 210 ms */
static int s_imu_ok;



#if defined(FAST_PATH) && defined(BOARD_WAVESHARE) && !defined(GIFT2)
/* P4: the sensor has a task of its own, one reading every 10 ms whatever the film is doing; A11 takes the newest one.
 * models/G3_G4_G5_fast.md, G7: 70 wait -> (10 ms) -> 71 read -> 70 */
#define SENSE_TASK
#define SENSE_MS 10
static portMUX_TYPE s_sense_mux = portMUX_INITIALIZER_UNLOCKED;
static int16_t s_sense[6];
static int s_sense_ok;
static struct { uint32_t n, min, max; uint64_t sum; } s_sense_gap;
static bool x70, x71;
static void sense_task(void *)
{
	TickType_t beat = xTaskGetTickCount();
	uint32_t prev = 0;
	x70 = 1; x71 = 0;
	for (;;) {
		if      (x70 == 1) { x70 = 0; x71 = 1; }                 /* T70: the next beat */
		else if (x71 == 1) { x71 = 0; x70 = 1; }                 /* T71: =1 */
		if (x70 == 1) vTaskDelayUntil(&beat, pdMS_TO_TICKS(SENSE_MS));
		if (x71 == 1) {
			int16_t a[3], g[3];
			const uint32_t t = micros();
			const int bad = qmi8658_read(a, g);
			portENTER_CRITICAL(&s_sense_mux);
			s_sense_ok = !bad;
			if (!bad) { memcpy(s_sense, a, sizeof a); memcpy(s_sense + 3, g, sizeof g); }
			if (prev) {
				const uint32_t d = t - prev;
				if (!s_sense_gap.n || d < s_sense_gap.min) s_sense_gap.min = d;
				if (d > s_sense_gap.max) s_sense_gap.max = d;
				s_sense_gap.sum += d; s_sense_gap.n++;
			}
			portEXIT_CRITICAL(&s_sense_mux);
			prev = t;
		}
	}
}
void hal_sense_start(void) { xTaskCreatePinnedToCore(sense_task, "sense", 2048, NULL, 3, NULL, 0); }
static int sense_latest(int16_t acc[3], int16_t gyr[3])
{
	portENTER_CRITICAL(&s_sense_mux);
	const int ok = s_sense_ok;
	memcpy(acc, s_sense, 6); memcpy(gyr, s_sense + 3, 6);
	portEXIT_CRITICAL(&s_sense_mux);
	return ok ? 0 : -1;
}
/* readings since the last call: number, mean, shortest and longest interval in us */
uint32_t hal_sense_stats(uint32_t *mean, uint32_t *lo, uint32_t *hi)
{
	portENTER_CRITICAL(&s_sense_mux);
	const uint32_t n = s_sense_gap.n;
	*mean = n ? (uint32_t)(s_sense_gap.sum / n) : 0; *lo = s_sense_gap.min; *hi = s_sense_gap.max;
	s_sense_gap.n = s_sense_gap.min = s_sense_gap.max = 0; s_sense_gap.sum = 0;
	portEXIT_CRITICAL(&s_sense_mux);
	return n;
}
#endif

int hal_imu_read(int16_t acc[3], int16_t gyr[3])
{
	uint32_t now = micros();
	if (s_imu_n > 0) {
		uint32_t gap = now - s_imu_prev_us;
		if (gap > s_gap_max) s_gap_max = gap;
		if (gap > s_gap_win_max) s_gap_win_max = gap;
		if (gap > 210000u) s_gap_late++;
		s_gap_sum += gap;
#ifdef CMP_SERIAL
		hal_log("[I] %.1f", gap / 1000.0);
#endif
		s_gap_n++;
	}
	s_imu_prev_us = now;
	s_imu_n++;
#if   USE_SCENARIO
	const char *lab;
#ifdef CMP_SERIAL                                /* the sensor is really read, as in the other program, but the cube counts as untouched */
	sense_latest(acc, gyr);
#endif
	scenario_accel(s_imu_n, acc);
#ifdef DEMO_TILT                                 /* for the camera: once the film runs, left and right are the hand's */
	if (s_imu_n > 10) acc[1] = hand;
#endif
	gyr[0] = gyr[1] = gyr[2] = 0;
#ifdef CMP_SERIAL
	if (g_cmp_tilt && s_imu_n > 20 && s_imu_n % 15 == 14) { acc[1] = -6000; hal_log("[T] tilt"); }
#endif
	lab = scenario_label(s_imu_n);
	if (lab) hal_log("[IMU] sample %u: %s", (unsigned)s_imu_n, lab);
	return 0;
#else
#if   defined(SENSE_TASK)
	if (!s_imu_ok || sense_latest(acc, gyr) != 0) return -1;
#else
	if (!s_imu_ok || qmi8658_read(acc, gyr) != 0) return -1;
#endif
	return 0;
#endif
}

uint32_t hal_fw_imu_samples(void) { return s_imu_n; }
uint32_t hal_fw_imu_gap_max_us(void) { return s_gap_max; }
uint32_t hal_fw_imu_gap_avg_us(void) { return s_gap_n ? (uint32_t)(s_gap_sum / s_gap_n) : 0; }
/* the window max resets on every read, so one slow moment at start-up does not hide the steady state */
uint32_t hal_fw_imu_gap_win_us(void) { uint32_t m = s_gap_win_max; s_gap_win_max = 0; return m; }
uint32_t hal_fw_imu_gap_late(void) { return s_gap_late; }

/* --------------------------------------------------------------- storage */
typedef struct { const uint8_t *p; size_t len, pos; int used; } EmbHandle;
static EmbHandle s_eh[4];
#ifdef CMP_SERIAL
#define s_use_sd 0                      /* the comparison reads its films from the flash, on both sides: no card driver in either program */
#else
static int s_use_sd;
#endif
#if defined(BOARD_WAVESHARE)
static File s_fh[4];
#endif

static const EmbFile *emb_find(const char *path)
{
	for (int i = 0; i < g_emb_count; i++)
		if (strcmp(g_emb_files[i].path, path) == 0) return &g_emb_files[i];
	return NULL;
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
	int n = 0;
	size_t dl = strlen(dir);
#if defined(BOARD_WAVESHARE)
	if (s_use_sd) {
		File d = SD_MMC.open(dir);
		if (!d || !d.isDirectory()) return 0;
		File f;
		while ((f = d.openNextFile()) && n < max) {
			if (!f.isDirectory()) {
				const char *nm = strrchr(f.name(), '/');
				nm = nm ? nm + 1 : f.name();
				if (nm[0] != '.' && has_ext(nm, ext)) { snprintf(names[n], HAL_NAME_LEN, "%s", nm); n++; }
			}
			f.close();
		}
		d.close();
		qsort(names, n, HAL_NAME_LEN, cmp_name);
		return n;
	}
#endif
	for (int i = 0; i < g_emb_count && n < max; i++) {
		const char *p = g_emb_files[i].path;
		if (strncmp(p, dir, dl) == 0 && p[dl] == '/' && !strchr(p + dl + 1, '/') && has_ext(p + dl + 1, ext)) {
			snprintf(names[n], HAL_NAME_LEN, "%s", p + dl + 1);
			n++;
		}
	}
	return n;   /* table is generated in sorted order */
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
	char a[HAL_NAME_LEN] = "", b[HAL_NAME_LEN] = "";
	size_t dl = strlen(dir);
	int n = 0;
	if (s_use_sd) {
		File d = SD_MMC.open(dir);
		if (!d || !d.isDirectory()) return 0;
		bool sub = false;
		for (String q = d.getNextFileName(&sub); q.length(); q = d.getNextFileName(&sub)) {      /* the names only: opening every file takes far longer */
			const char *nm = strrchr(q.c_str(), '/');
			nm = nm ? nm + 1 : q.c_str();
			if (!sub && nm[0] != '.' && strlen(nm) < HAL_NAME_LEN && (has_ext(nm, e1) || has_ext(nm, e2))) n += step_better(nm, from, step, a, b);
		}
		d.close();
	} else {
#ifdef CMP_SERIAL                                    /* the same folders as in fw/cmp/up_main.cpp */
		if (g_movie_set > 2 && strcmp(dir, "/movie") == 0) {
			for (int i = 0; i < g_movie_set; i++) { char nm[32]; snprintf(nm, sizeof nm, "clip_%03d_240x240_20fps.mjpeg", i); n += step_better(nm, from, step, a, b); }
		} else if (g_movie_set == 2 && strcmp(dir, "/movie") == 0) {
			n = step_better("broken.mjpeg", from, step, a, b) + step_better("butterfly_240x240_20fps.mjpeg", from, step, a, b);
		} else
#endif
		for (int i = 0; i < g_emb_count; i++) {
			const char *p = g_emb_files[i].path;
			if (strncmp(p, dir, dl) == 0 && p[dl] == '/' && !strchr(p + dl + 1, '/') && (has_ext(p + dl + 1, e1) || has_ext(p + dl + 1, e2)))
				n += step_better(p + dl + 1, from, step, a, b);
		}
	}
	if (n) snprintf(out, HAL_NAME_LEN, "%s", a[0] ? a : b);
	return n;
}
#endif

long hal_file_load(const char *path, uint8_t *buf, long max)
{
#if defined(BOARD_WAVESHARE)
	if (s_use_sd) {
		File f = SD_MMC.open(path);
		if (!f) return -1;
		long n = f.read(buf, max);
		f.close();
		return n;
	}
#endif
	const EmbFile *e = emb_find(path);
	if (!e) return -1;
	long n = (long)e->len < max ? (long)e->len : max;
	memcpy(buf, e->data, n);
	return n;
}

int hal_file_open(const char *path)
{
	int h;
#if defined(BOARD_WAVESHARE)
	if (s_use_sd) {
		for (h = 0; h < 4 && s_fh[h]; h++) ;
		if (h == 4) return -1;
		s_fh[h] = SD_MMC.open(path);
		return s_fh[h] ? h : -1;
	}
#endif
#ifdef CMP_SERIAL
	if (!strcmp(path, "/movie/broken.mjpeg")) path = "/eoi/broken.mjpeg";
	if (!strncmp(path, "/movie/clip_", 12)) path = "/movie/butterfly_240x240_20fps.mjpeg";
#endif
	const EmbFile *e = emb_find(path);
	if (!e) return -1;
	for (h = 0; h < 4 && s_eh[h].used; h++) ;
	if (h == 4) return -1;
	s_eh[h].p = e->data; s_eh[h].len = e->len; s_eh[h].pos = 0; s_eh[h].used = 1;
	return h;
}

int hal_file_read(int h, uint8_t *buf, int n)
{
	if (h < 0 || h >= 4) return -1;
#if defined(BOARD_WAVESHARE)
	if (s_use_sd) return s_fh[h] ? s_fh[h].read(buf, n) : -1;
#endif
	EmbHandle *e = &s_eh[h];
	if (!e->used) return -1;
	if ((size_t)n > e->len - e->pos) n = (int)(e->len - e->pos);
#ifdef DEMO_TILT                                 /* the demo's films are kept once and read as two rounds of themselves */
	{ const EmbFile f = { "", e->p, e->len }; demo_read(&f, e->pos, (uint8_t *)buf, (size_t)n); }
#else
	memcpy(buf, e->p + e->pos, n);
#endif
	e->pos += n;
	return n;
}

void hal_file_close(int h)
{
	if (h < 0 || h >= 4) return;
#if defined(BOARD_WAVESHARE)
	if (s_use_sd) { if (s_fh[h]) s_fh[h].close(); s_fh[h] = File(); return; }
#endif
	s_eh[h].used = 0;
}

const char *hal_fw_storage_name(void) { return s_use_sd ? "SD card" : "embedded flash"; }

const uint8_t *hal_menu_card(int app, size_t *len)
{
	char p[32];
	snprintf(p, sizeof p, "/system/menu_%d.jpg", app);
	const EmbFile *e = emb_find(p);
	if (!e) return NULL;
	*len = e->len;
	return e->data;
}

/* --------------------------------------------------------------- display */
static uint32_t s_pix_hash = PIXHASH_INIT, s_frames;

void hal_lcd_push(int x, int y, int w, int h, const uint16_t *px)
{
#ifndef NO_CHECK_WORK                       /* timing builds leave the verification out */
	s_pix_hash = pixhash_block(s_pix_hash, x, y, w, h, px);
#endif
#if (defined(BOARD_WAVESHARE) || defined(BOARD_K10)) && (defined(GIFT2) || defined(LCD_DMA))
	st7789_push_async(x, y, w, h, px);      /* queued: decoding goes on while the strip is sent */
#elif defined(BOARD_WAVESHARE) || defined(BOARD_K10)
	st7789_push(x, y, w, h, px);
#endif
}

#if defined(GIFT2) || defined(LCD_DMA)
void hal_lcd_push_async(int x, int y, int w, int h, const uint16_t *px) { hal_lcd_push(x, y, w, h, px); }
#ifdef FAST_PATH
static uint32_t s_strip_bytes;
uint32_t hal_fw_strip_bytes(void) { return s_strip_bytes; }
uint16_t *hal_lcd_band(void) { return st7789_strip(); }
int hal_lcd_acquire(void) { return st7789_acquire(); }
void *hal_work_alloc(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
void hal_work_free(void *p) { heap_caps_free(p); }
void hal_lcd_release(void) { st7789_release(); }
void hal_lcd_band_send(int y, int x0, int x1)
{
	st7789_strip_send(y, x0, x1);
	if (x0 < x1) s_strip_bytes += (uint32_t)(x1 - x0) * 32u;
}
#endif
void hal_lcd_wait(void)
{
#if defined(BOARD_WAVESHARE) || defined(BOARD_K10)
	st7789_wait();
#endif
}
#endif


void hal_lcd_frame_done(const char *tag)
{
	s_frames++;
	if ((strstr(tag, ".mjpeg") == NULL && strcmp(tag, "video") != 0) || s_frames % 50 == 0)
		hal_log("[LCD] frame %u done (%s) stream_hash=%08X", (unsigned)s_frames, tag, (unsigned)s_pix_hash);
}

uint32_t hal_fw_pix_hash(void) { return s_pix_hash; }
uint32_t hal_fw_frames(void) { return s_frames; }

void hal_backlight(uint8_t percent)
{
#if defined(BOARD_WAVESHARE)
	ledcWrite(1, (uint32_t)percent * 255u / 100u);
#else
	(void)percent;
#endif
}

/* ----------------------------------------------------------------- power */
void hal_cpu_freq(int mhz)
{
	if (mhz != (int)getCpuFrequencyMhz()) {
		Serial.flush();
		setCpuFrequencyMhz(mhz);
		hal_log("[HAL] cpu %d MHz", mhz);
	}
}

int hal_cpu_freq_get(void) { return (int)getCpuFrequencyMhz(); }
int hal_temp_c(void) { float t = temperatureRead(); return (t > -40.0f && t < 125.0f) ? (int)t : 0; }



/* ------------------------------------------------------------------ init */
void hal_fw_init(void)
{
#if defined(BOARD_WAVESHARE)
#ifndef LCD_MADCTL
#define LCD_MADCTL 0x00
#endif
#ifndef LCD_ROW_OFFSET
#define LCD_ROW_OFFSET 80
#endif
	ledcSetup(1, 1000, 8);              /* backlight GPIO20, active high */
	ledcAttachPin(20, 1);
	ledcWrite(1, 0);
	st7789_init(40, 41, 39, 38, 42, 40000000, LCD_MADCTL, 1, 0, LCD_ROW_OFFSET);
	st7789_fill(0x0000);
	int id = qmi8658_init(47, 48, 0x6B);
	s_imu_ok = (id == 0x05);
	hal_log("[HAL] QMI8658 who_am_i=0x%02X %s", id & 0xFF, s_imu_ok ? "ok" : "NOT FOUND");
#ifndef CMP_SERIAL
	pinMode(17, OUTPUT);
	digitalWrite(17, HIGH);             /* D3 high: keep the card in SD mode */
	SD_MMC.setPins(21, 18, 16);
	if (SD_MMC.begin("/sdcard", true, false, 20000)) {   /* 1-bit, never format */
		File d = SD_MMC.open("/image");
		s_use_sd = d && d.isDirectory();
		if (d) d.close();
	}
#endif
	hal_log("[HAL] storage: %s", hal_fw_storage_name());
#ifdef SENSE_TASK
	if (s_imu_ok) hal_sense_start();
#endif
#else
	s_imu_ok = 1;
	hal_log("[HAL] mock board: embedded files, scripted IMU, LCD = stream hash");
#endif
}
