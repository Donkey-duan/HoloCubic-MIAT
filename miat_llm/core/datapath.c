/* datapath.c - Action / Datapath functions of the reconstructed HoloCubic system.
 *
 * One function per GRAFCET action (state/action table in the report).
 * Algorithms are taken from HoloCubic_AIO (commit e9ccb5c, 2025-03-31):
 *   A1  <- src/driver/imu.cpp            IMU::getAction(), getVirtureMotion6()
 *   A2  <- src/sys/app_controller.cpp    AppController::main_process(), app_exit()
 *   A3  <- src/app/picture/picture.cpp   picture_init(), picture_process()
 *   A4  <- src/app/media_player/        media_player_process(), readJpegFromFile()
 *   A5  <- lib/TJpg_Decoder/tjpgd.c      jd_prepare(), mcu_load(), mcu_output()
 * Functions only read/write the interface variables of miat_sys.h and call the
 * HAL; they never change a state register.
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "miat_sys.h"
#include "hw_accel.h"
#ifdef VID_TIMEBASE
#include "vidpace.h"
#endif
#ifdef FAST_COLOR
#include "fastcolor.h"
#endif
#include "../hal/hal.h"
#include "../jpeg/tjpgd.h"
#include "../prof/cyc.h"

/* ------------------------------------------------ interface variables */
ActType g_act = ACT_UNKNOWN;
ImuSample g_imu;
ActType g_inst = ACT_UNKNOWN;
RunMode g_mode = MODE_MENU;
AppId g_app = APP_PICTURE;
const uint8_t *g_jpg;
size_t g_jpg_len;
const char *g_jpg_tag = "";

SysConfig g_sys_cfg;
PicConfig g_pic_cfg;
MediaConfig g_media_cfg;

Cond c;
int f_init_ok, f_init_fail, f_imu_ok, f_refresh, f_need_open, f_vid_ok;
int f_frame_ready, f_eof, f_hdr_ok, f_ent_ok, f_mcu_left, f_decode_req, f_quit;
#ifdef VID_TIMEBASE
int f_vid_due, f_vid_late;
#endif
int f_hw_done, f_pref_done, f_pref_ok;
SysStats g_stats;

/* per-stage tick counters (profiling, read by the platform main) */
uint64_t g_prof[6];   /* 0: A51, 1: A52, 2: A53, 3: A54, 4: A55, 5: A53'+A54' wait */

#if   defined(CR1)
static const char *const k_app_name[APP_NUM] = { "Picture", "Media", "Slide" };
#else
static const char *const k_app_name[APP_NUM] = { "Picture", "Media" };
#endif
static const char *const k_act_name[] = { "TURN_RIGHT", "RETURN", "TURN_LEFT", "UP", "DOWN",
                                          "GO_FORWARD", "SHAKE", "UNKNOWN" };

/* ---------------------------------------------------------- A1 data */
#define ACTION_HISTORY_BUF_LEN 5
static uint32_t s_last_imu_ms;
static ActType s_hist[ACTION_HISTORY_BUF_LEN];
static int s_hist_ind;

/* ---------------------------------------------------------- A2 data */
static int s_menu_dirty;

/* Large buffers (100 KB). With BIG_BUFS_EXTERNAL the HAL supplies them at sysInit
 * (ESP32-S3 with PSRAM: internal RAM stays free for WiFi, TLS and BLE); otherwise
 * they are static arrays. Only their place changes, never their use. */
#define BIG_BUF(name, size) static uint8_t name[size]

/* ---------------------------------------------------------- A3 data */
#ifdef FAST_PATH
#include "fastdec.h"
#if defined(HW_ACCEL) || defined(GIFT) || defined(BIG_BUFS_EXTERNAL) || defined(DEMO_P4) || !defined(VID_TIMEBASE)
#error "FAST_PATH is for the base system with the time base"
#endif
/* Memory only while it is needed (models/G3_G4_G5_fast.md): the folder is not kept as a table, only the name of the
 * file being shown; photos and film frames are decoded while they are read, so a picture may have any size;
 * the decoder's memory and the display's strips exist from the first picture until the film or the still is done. */
#define IMG_EXT ".jpg", ".JPG"
#define VID_EXT ".mjpeg", ".MJPEG"
static char s_img_name[HAL_NAME_LEN], s_vid_name[HAL_NAME_LEN];
static int s_src_h = -1, s_src_film;        /* the file A5 reads from, -1: memory; 1: a film, a picture ends at its end marker */
#define IMG_NAME s_img_name
#define VID_NAME s_vid_name
#else
#define IMG_NAME s_img_names[s_img_pos]
#define VID_NAME s_vid_names[s_vid_pos]
#endif
#define IMG_BUF_SIZE (64 * 1024)
#ifndef FAST_PATH
static char s_img_names[HAL_MAX_FILES][HAL_NAME_LEN];
#endif
static int s_img_n, s_img_pos, s_img_dir, s_img_first;
#ifdef CR1
/* A3 and A3' (slideshow) share G3; only their folder and interval differ (models/G2_cr1.md) */
#define SLIDE_SWITCH_MS 5000
static const char *s_img_folder = "/image";
static uint32_t s_img_period;
#endif
static uint32_t s_img_ms;
static char s_img_path[2 * HAL_NAME_LEN];
#ifndef FAST_PATH
BIG_BUF(s_img_buf, IMG_BUF_SIZE);
#endif

/* ---------------------------------------------------------- A4 data */
#define EACH_READ_SIZE 2500         /* same values as mjpeg_decoder.cpp */
#ifndef FAST_PATH
#define MOVIE_BUFFER_SIZE 20000
#define JPEG_BUFFER_SIZE 16384      /* original 10000, see A43 note */
#endif
enum { OPEN_FIRST, OPEN_SAME, OPEN_NEXT };
#ifndef FAST_PATH
static char s_vid_names[HAL_MAX_FILES][HAL_NAME_LEN];
#endif
static int s_vid_n, s_vid_pos, s_vid_dir, s_vid_h = -1, s_open_reason, s_open_fail;
static char s_vid_path[2 * HAL_NAME_LEN];
#ifdef FAST_PATH
static int s_pos, s_tail;            /* s_wk->stream: next byte, end of what was read */
static int s_fend, s_ff;             /* the end marker of the picture has been passed; the last byte was 0xFF */
#else
BIG_BUF(s_stream, MOVIE_BUFFER_SIZE);
static int s_tail, s_scan;
BIG_BUF(s_frame, JPEG_BUFFER_SIZE);
#endif
static uint32_t s_trigger_ms;
#ifdef P5_LOG
/* P5 measurement: one [F] line per frame that reaches the panel (its media index), one [D] line
 * per frame dropped by the time base, one [C] line per clip with the clock and chip temperature.
 * tools/p5_stats.py turns them into speed, frame delay, drop rate and frame intervals. */
static uint32_t s_p5_k;                 /* media index of the frame now being decoded */
static uint32_t s_p5_clipk;             /* without a time base: frames shown since the clip opened */
#endif
#ifdef VID_TIMEBASE
#ifndef VID_FPS
#define VID_FPS 20u                 /* the clips in data/ are 20 fps; MJPEG carries no rate */
#endif
#define CLK_SERVICE_MS 100u         /* G6 runs this often */
static uint32_t s_vid_t0;           /* ms at the first frame of the clip (0 = not started) */
static uint32_t s_vid_frame;        /* the frame A43 is holding, 0-based */
static uint32_t s_vid_shown;        /* frames of this clip handed to A5 */
static uint32_t s_vid_first, s_vid_last;   /* ms of this clip's first and last shown frame */
static uint32_t s_vid_slack;        /* ms that were left when that frame was ready, for A61 */
static uint32_t s_vid_slack_k;      /* the frame it was taken for: once per frame, not while step 46 waits */
#ifdef FAST_PATH
static int f_vid_slack;             /* a frame has been measured since A61 last looked */
static int f_vid_behind;            /* one was ready more than half a period after its time: the next step would be a dropped frame */
#endif
static uint32_t s_clk_ms;           /* last run of the clock service */
static uint32_t s_vid_ms_all;       /* play time of the clips already finished (P5 report) */
static uint32_t s_vid_frames_all;   /* frames those clips showed (P5 report) */
#ifndef VID_TEMP_HOT
#define VID_TEMP_HOT 80             /* C: the chip goes to 80 MHz whatever the frames need */
#endif
#endif
uint32_t g_dropped_frames;

/* ---------------------------------------------------------- A5 data */
typedef struct { const uint8_t *p; size_t len, pos; } MemSrc;
static JDEC s_jd;
static MemSrc s_src;
#ifndef FAST_PATH
static JSTAGE s_st;
#endif
#ifdef FAST_PATH
#define MCU_ROW (FD_STRIDE / 16)
typedef struct {
	JSTAGE st;
	uint8_t pool[TJPGD_WORKSPACE_SIZE + 16] __attribute__((aligned(4)));   /* + 16: the block buffer at its end is moved up to a 16-byte address */
	uint16_t seen[MCU_ROW * MCU_ROW][4];      /* the four colours of every flat MCU on the panel */
	uint8_t seen_ok[MCU_ROW * MCU_ROW];
	uint8_t stream[EACH_READ_SIZE];           /* the piece of the file being decoded */
} Work;
static Work *s_wk;                          /* NULL: nothing is being shown that needs it */
#define s_st (s_wk->st)
#define s_pool (s_wk->pool)
#define s_seen (s_wk->seen)
#define s_seen_ok (s_wk->seen_ok)
static FdInfo s_fi;
static int s_fast;                          /* this picture is 240 wide 4:2:0: core/fastdec.c and the strips */
static jd_yuv_t *s_yuv;
static uint16_t *s_band;                    /* the display strip being filled, NULL between strips */
static int s_ch0, s_ch1;                    /* columns of it that differ from what the panel shows */
#else
static uint8_t s_pool[TJPGD_WORKSPACE_SIZE] __attribute__((aligned(4)));
#endif
#ifdef HW_ACCEL
static JSTAGE s_next;               /* prefetched MCU (parallel branch 54) */
static int s_has_next;
#endif

#ifdef FAST_PATH
static int workOpen(void)
{
	if (s_wk) return 1;
	s_wk = (Work *)hal_work_alloc(sizeof *s_wk);
	if (s_wk && !hal_lcd_acquire()) { hal_work_free(s_wk); s_wk = NULL; }
	if (!s_wk) { hal_log("[A5] no memory for the decoder"); return 0; }
	memset(s_seen_ok, 0, sizeof s_seen_ok);
	s_pos = s_tail = 0;
	return 1;
}
static void workClose(void)                 /* a still picture needs neither the decoder nor the strips any more */
{
	if (g_mode == MODE_APP && g_app == APP_MEDIA) return;
	hal_lcd_release();
	hal_work_free(s_wk);
	s_wk = NULL;
}
static int refill(void)                     /* the next piece of the file; 0 at its end */
{
	int n = hal_file_read(s_src_h, s_wk->stream, EACH_READ_SIZE);
	s_pos = 0;
	s_tail = n > 0 ? n : 0;
	return s_tail;
}
/* how many of the k bytes at p belong to this film picture: all, or up to and with its end marker */
static size_t upto_eoi(const uint8_t *p, size_t k)
{
	size_t i = 0;
	if (s_ff && k && p[0] == 0xD9) { s_ff = 0; s_fend = 1; return 1; }
	s_ff = 0;
	while (i < k) {
		const uint8_t *q = (const uint8_t *)memchr(p + i, 0xFF, k - i);
		if (!q) break;
		i = (size_t)(q - p) + 1;
		if (i == k) { s_ff = 1; break; }
		if (p[i] == 0xD9) { s_fend = 1; return i + 1; }
	}
	return k;
}
static size_t in_file(uint8_t *buf, size_t n)       /* buf NULL: skip */
{
	size_t got = 0, k;
	while (got < n && !(s_src_film && s_fend)) {
		if (s_pos == s_tail && !refill()) break;
		k = (size_t)(s_tail - s_pos);
		if (k > n - got) k = n - got;
		if (s_src_film) k = upto_eoi(s_wk->stream + s_pos, k);
		if (buf) memcpy(buf + got, s_wk->stream + s_pos, k);
		s_pos += (int)k;
		got += k;
	}
	return got;
}
#endif

static size_t in_mem(JDEC *jd, uint8_t *buf, size_t n)
{
	MemSrc *s = (MemSrc *)jd->device;
#ifdef FAST_PATH
	if (s_src_h >= 0) return in_file(buf, n);
#endif
	if (n > s->len - s->pos) n = s->len - s->pos;
	if (buf) memcpy(buf, s->p + s->pos, n);
	s->pos += n;
	return n;
}

#ifndef FAST_PATH
static int ends_with(const char *s, const char *a, const char *b)
{
	size_t n = strlen(s), m = strlen(a);
	return n >= m && (strcmp(s + n - m, a) == 0 || strcmp(s + n - m, b) == 0);
}
#endif

#ifdef FAST_PATH
static void srcClose(void)                  /* a film stays open: A42 owns it */
{
	if (s_src_h >= 0 && !s_src_film) hal_file_close(s_src_h);
	s_src_h = -1;
	s_src_film = 0;
}
#else
static int list_filtered(const char *dir, char names[][HAL_NAME_LEN], const char *e1, const char *e2)
{
	char tmp[HAL_MAX_FILES][HAL_NAME_LEN];
	int n = hal_storage_list(dir, tmp, HAL_MAX_FILES), i, k = 0;
	for (i = 0; i < n; i++)
		if (ends_with(tmp[i], e1, e2)) { strcpy(names[k], tmp[i]); k++; }
	return k;
}
#endif

/* ===================================================== input sampling */
void sampleInputs(void)
{
	uint32_t now = hal_millis();
	g_stats.scans++;
	c.tick = (uint32_t)(now - s_last_imu_ms) >= g_sys_cfg.imu_period_ms;
	c.menu = (g_mode == MODE_MENU);
	c.app = (g_mode == MODE_APP);
	c.go = (g_act == ACT_GO_FORWARD);
	c.leave = (g_act == ACT_RETURN) || f_quit;
#ifdef CR1
	c.pic = (g_app == APP_PICTURE) || (g_app == APP_SLIDE);     /* an image application: A3 or A3' */
#else
	c.pic = (g_app == APP_PICTURE);
#endif
	c.media = (g_app == APP_MEDIA);
	c.decode_req = f_decode_req;
	c.init_ok = f_init_ok;
	c.init_fail = f_init_fail;
	c.imu_ok = f_imu_ok;
	c.refresh = f_refresh;
	c.need_open = f_need_open;
	c.vid_ok = f_vid_ok;
	c.frame_ready = f_frame_ready;
	c.eof = f_eof;
#ifdef VID_TIMEBASE
	c.vid_due = f_vid_due;
	c.vid_late = f_vid_late;
	c.clk_due = (uint32_t)(hal_millis() - s_clk_ms) >= CLK_SERVICE_MS;
#endif
	c.hdr_ok = f_hdr_ok;
	c.ent_ok = f_ent_ok;
	c.mcu_left = f_mcu_left;
	c.hw_done = f_hw_done;
	c.pref_done = f_pref_done;
	c.pref_ok = f_pref_ok;
}

#ifdef STRIP_SCAN
int f_row_done;                          /* A55 has pushed the last MCU of a row */
void sampleDecode(void) { c.hdr_ok = f_hdr_ok; c.ent_ok = f_ent_ok; c.mcu_left = f_mcu_left; }
#endif

/* ============================================================ state 0 / 6 */
void sysInit(void)
{
	/* configuration (Control arrows); defaults of the original firmware */
	g_sys_cfg.auto_start_app = -1;
	g_sys_cfg.power_mode = 1;
	g_sys_cfg.backlight = 80;
#ifdef MPU_ORDER
	g_sys_cfg.mpu_order = MPU_ORDER;   /* IMU mounting of the target board (build flag) */
#else
	g_sys_cfg.mpu_order = 0;
#endif
	g_sys_cfg.imu_period_ms = 200;      /* xTimerAction period */
	g_pic_cfg.switch_interval_ms = 3000; /* original default 10000 ms; 3 s for the demo */
	g_media_cfg.switch_flag = 1;
	g_media_cfg.power_flag = 0;

	hal_cpu_freq(g_sys_cfg.power_mode ? 240 : 80);
	hal_backlight((uint8_t)g_sys_cfg.backlight);
	memset(s_hist, 0, sizeof s_hist);
	for (int i = 0; i < ACTION_HISTORY_BUF_LEN; i++) s_hist[i] = ACT_UNKNOWN;
	s_hist_ind = 0;
	s_last_imu_ms = hal_millis();
	g_mode = MODE_MENU;
	g_app = APP_PICTURE;
	s_menu_dirty = 1;                   /* first menu card is drawn by A21 */
	f_init_ok = (hal_menu_card(0, &g_jpg_len) != NULL);
	f_init_fail = !f_init_ok;
	hal_log("[A0] sysInit %s, cpu=%d MHz, backlight=%d%%", f_init_ok ? "ok" : "FAILED",
	        hal_cpu_freq_get(), g_sys_cfg.backlight);
}

void safeStop(void)
{
	static int logged;
	hal_backlight(0);
	if (!logged) { hal_log("[A0] safe stop: initialisation failed"); logged = 1; }
}

/* ================================================================ A1 */
void clearAction(void)
{
	g_act = ACT_UNKNOWN;                /* event of the previous cycle consumed */
}

/* A11: read motion sample, apply mounting orientation (getVirtureMotion6) */
void readImu(void)
{
	int16_t a[3], g[3], t;
#ifdef IMU_BEAT
	/* a fixed beat: a reading that waited for a picture does not push the next ones back */
	s_last_imu_ms += g_sys_cfg.imu_period_ms;
	if (hal_millis() - s_last_imu_ms >= g_sys_cfg.imu_period_ms) s_last_imu_ms = hal_millis();
#else
	s_last_imu_ms = hal_millis();
#endif
	if (hal_imu_read(a, g) != 0) { f_imu_ok = 0; return; }
	if (g_sys_cfg.mpu_order & 0x01) { a[0] = -a[0]; g[0] = -g[0]; }
	if (g_sys_cfg.mpu_order & 0x02) { a[1] = -a[1]; g[1] = -g[1]; }
	if (g_sys_cfg.mpu_order & 0x04) { a[2] = -a[2]; g[2] = -g[2]; }
	if (g_sys_cfg.mpu_order & 0x08) { t = a[0]; a[0] = a[1]; a[1] = t; t = g[0]; g[0] = g[1]; g[1] = t; }
	memcpy(g_imu.acc, a, sizeof a);
	memcpy(g_imu.gyr, g, sizeof g);
	f_imu_ok = 1;
}

/* A12: threshold classification (IMU::getAction lines 98-133).
 * Fix: the original tests action_info.v_ax (never written) for the x-axis shake,
 * so x-axis SHAKE was unreachable; the sample value is used here. */
void classifyAction(void)
{
	ActType a = ACT_UNKNOWN;
	int16_t ax = g_imu.acc[0], ay = g_imu.acc[1];
	if (ay > 4000) a = ACT_TURN_LEFT;
	else if (ay < -4000) a = ACT_TURN_RIGHT;
	else if (ay > 1000 || ay < -1000) a = ACT_SHAKE;
	if (a == ACT_UNKNOWN) {
		if (ax > 5000) a = ACT_UP;
		else if (ax < -5000) a = ACT_DOWN;
		else if (ax > 1000 || ax < -1000) a = ACT_SHAKE;
	}
	g_inst = a;
}

/* A13: short / long press (IMU::getAction lines 135-178): three equal samples
 * in a row upgrade UP to GO_FORWARD and DOWN to RETURN. */
void detectLongPress(void)
{
	int idx, second, third, hold = 0;
	ActType ev = ACT_UNKNOWN;
	s_hist_ind = (s_hist_ind + 1) % ACTION_HISTORY_BUF_LEN;
	idx = s_hist_ind;
	s_hist[idx] = g_inst;
	second = (idx + ACTION_HISTORY_BUF_LEN - 1) % ACTION_HISTORY_BUF_LEN;
	third = (idx + ACTION_HISTORY_BUF_LEN - 2) % ACTION_HISTORY_BUF_LEN;
	if (g_inst != ACT_UNKNOWN) ev = g_inst;
	if (s_hist[idx] == s_hist[second] && s_hist[second] == s_hist[third]) {
		if (g_inst == ACT_UP) { hold = 1; ev = ACT_GO_FORWARD; }
		else if (g_inst == ACT_DOWN) { hold = 1; ev = ACT_RETURN; }
		if (hold) { s_hist[second] = ACT_UNKNOWN; s_hist[third] = ACT_UNKNOWN; }
	}
	g_act = ev;
	if (ev != ACT_UNKNOWN) {
		g_stats.gestures++;
		hal_log("[A1] gesture %s", k_act_name[ev]);
	}
}

/* ================================================================ A2 */
#ifdef FAST_PATH
/* something to draw or a gesture: full clock now; A61 takes it back when a second has passed without any */
static uint32_t s_wake_ms;
static int s_clk_floor = 80;            /* the lowest clock that has kept up with what is playing */
static void wake(void)
{
	s_wake_ms = hal_millis();
	s_clk_floor = 80;
#ifdef CMP_SERIAL
	if (g_fix_mhz) return;
#endif
	if (hal_cpu_freq_get() < 240) hal_cpu_freq(240);
}
#endif

static void show_menu_card(void)
{
#ifdef FAST_PATH
	wake();
	srcClose();
#endif
	g_jpg = hal_menu_card(g_app, &g_jpg_len);
	g_jpg_tag = k_app_name[g_app];
	f_decode_req = (g_jpg != NULL);
}

/* A21: menu navigation (AppController::main_process, app_exit_flag == 0) */
void navigateMenu(void)
{
	if (g_act == ACT_TURN_LEFT) {
		g_app = (AppId)((g_app + 1) % APP_NUM);
		s_menu_dirty = 1;
	} else if (g_act == ACT_TURN_RIGHT) {
		g_app = (AppId)((g_app - 1 + APP_NUM) % APP_NUM);
		s_menu_dirty = 1;
	}
	if (s_menu_dirty) {
		show_menu_card();
		s_menu_dirty = 0;
		hal_log("[A2] menu -> %s", k_app_name[g_app]);
	} else {
		f_decode_req = 0;
	}
}

/* A22: start the selected application (app_init of picture / media) */
void appEnter(void)
{
	g_mode = MODE_APP;
	f_quit = 0;
	f_decode_req = 0;
#ifdef CR1
	if (g_app == APP_PICTURE || g_app == APP_SLIDE) {
		s_img_folder = (g_app == APP_SLIDE) ? "/slide" : "/image";
		s_img_period = (g_app == APP_SLIDE) ? SLIDE_SWITCH_MS : g_pic_cfg.switch_interval_ms;
		s_img_n = list_filtered(s_img_folder, s_img_names, ".jpg", ".JPG");
#else
	if (g_app == APP_PICTURE) {
#ifdef FAST_PATH
		s_img_name[0] = 0;
		{ char first[HAL_NAME_LEN]; s_img_n = hal_storage_step("/image", IMG_EXT, "", 1, first); }
#else
		s_img_n = list_filtered("/image", s_img_names, ".jpg", ".JPG");
#endif
#endif
		s_img_pos = -1;
		s_img_dir = 1;
		s_img_first = 1;
		s_img_ms = hal_millis();
	} else {
#ifdef FAST_PATH
		s_vid_name[0] = 0;
		{ char first[HAL_NAME_LEN]; s_vid_n = hal_storage_step("/movie", VID_EXT, "", 1, first); }
#else
		s_vid_n = list_filtered("/movie", s_vid_names, ".mjpeg", ".MJPEG");
#endif
		s_vid_pos = -1;
		s_vid_dir = 1;
		s_open_reason = OPEN_FIRST;
		s_open_fail = 0;
		s_vid_h = -1;
		f_need_open = 1;
		s_trigger_ms = hal_millis();
#ifdef FAST_PATH
		wake();
#else
		hal_cpu_freq(240);
#endif
	}
#ifdef CR1
	hal_log("[A2] enter %s (%d files)", k_app_name[g_app], g_app != APP_MEDIA ? s_img_n : s_vid_n);
#else
	hal_log("[A2] enter %s (%d files)", k_app_name[g_app], g_app == APP_PICTURE ? s_img_n : s_vid_n);
#endif
}

/* A23: exit the application (AppController::app_exit + exit_callback) */
void appExit(void)
{
	if (g_app == APP_MEDIA && s_vid_h >= 0) { hal_file_close(s_vid_h); s_vid_h = -1; }
#ifdef FAST_PATH
	srcClose();
#endif
#ifndef FAST_PATH                       /* there the menu card wants the clock first, then A61 lowers it */
	hal_cpu_freq(g_sys_cfg.power_mode ? 240 : 80);
#endif
	g_mode = MODE_MENU;
	f_quit = 0;
	show_menu_card();
	hal_log("[A2] exit %s -> menu", k_app_name[g_app]);
}

/* ================================================================ A3 */
/* A31: page-turn gesture and auto-play timer (picture_process lines 143-168) */
#ifdef IMU_BEAT
/* The original stands still after a change (300 ms for a photo, 400 ms for a film) so that one tilt does not count twice.
 * Here the new picture comes at once; only a second turn within that time is left out. */
static uint32_t s_turn_ms;
static int s_turned;
static int turnHeld(uint32_t hold)              /* 1 = a turn that comes too soon after the last one */
{
	if (g_act != ACT_TURN_RIGHT && g_act != ACT_TURN_LEFT) return 0;
	if (s_turned && hal_millis() - s_turn_ms < hold) return 1;
	s_turned = 1; s_turn_ms = hal_millis();
	return 0;
}
#else
#define turnHeld(hold) 0
#endif
void checkSwitch(void)
{
	uint32_t now = hal_millis();
	f_decode_req = 0;
	f_refresh = 0;
	if (s_img_n == 0) { f_quit = 1; return; }      /* no image directory: leave the app */
	if (turnHeld(300)) ;
	else if (g_act == ACT_TURN_RIGHT) { s_img_dir = 1; f_refresh = 1; }
	else if (g_act == ACT_TURN_LEFT) { s_img_dir = -1; f_refresh = 1; }
	if (s_img_first) { f_refresh = 1; s_img_first = 0; s_img_dir = 1; }
#ifdef CR1
	if (s_img_period != 0 && (uint32_t)(now - s_img_ms) >= s_img_period)
#else
	if (g_pic_cfg.switch_interval_ms != 0 && (uint32_t)(now - s_img_ms) >= g_pic_cfg.switch_interval_ms)
#endif
		f_refresh = 1;
}

/* A32: choose next file in the browsing direction (get_next_file) */
void selectNextImage(void)
{
#ifdef FAST_PATH
	hal_storage_step("/image", IMG_EXT, s_img_name, s_img_dir, s_img_name);
	snprintf(s_img_path, sizeof s_img_path, "/image/%.47s", s_img_name);
#else
	s_img_pos = (s_img_pos + s_img_dir + s_img_n) % s_img_n;
#ifdef CR1
	snprintf(s_img_path, sizeof s_img_path, "%s/%.40s", s_img_folder, s_img_names[s_img_pos]);
#else
	snprintf(s_img_path, sizeof s_img_path, "/image/%.40s", s_img_names[s_img_pos]);
#endif
#endif
}

/* A33: load the JPEG into memory (original streamed it from SD inside the decoder) */
void loadImage(void)
{
#ifdef FAST_PATH
	long n;                                 /* opened here, read by A51 and A52 while they decode */
	wake();
	srcClose();
	s_src_h = hal_file_open(s_img_path);
	s_pos = s_tail = 0;
	n = s_src_h >= 0;
	s_img_ms = hal_millis();
	if (n > 0) {
		g_jpg = NULL;
#else
	long n = hal_file_load(s_img_path, s_img_buf, IMG_BUF_SIZE);
	s_img_ms = hal_millis();
	if (n > 0) {
		g_jpg = s_img_buf;
#endif
		g_jpg_len = (size_t)n;
		g_jpg_tag = IMG_NAME;
		f_decode_req = 1;
		g_stats.images++;
#ifdef FAST_PATH
		hal_log("[A3] open %s", s_img_path);
#else
		hal_log("[A3] load %s (%ld B)", s_img_path, n);
#endif
	} else {
		f_decode_req = 0;
		hal_log("[A3] cannot load %s", s_img_path);
	}
}

/* ================================================================ A4 */
/* A41: switch gesture and idle timer (media_player_process lines 176-214) */
void handleVideoGesture(void)
{
	f_decode_req = 0;
	if (turnHeld(400)) ;
	else if (g_act == ACT_TURN_RIGHT) { s_vid_dir = 1; s_open_reason = OPEN_NEXT; f_need_open = 1; }
	else if (g_act == ACT_TURN_LEFT) { s_vid_dir = -1; s_open_reason = OPEN_NEXT; f_need_open = 1; }
	if (g_act != ACT_UNKNOWN) {
		s_trigger_ms = hal_millis();
#ifdef FAST_PATH
		if (f_need_open) wake();                /* only a new film needs it; a shake does not */
#else
		if (hal_cpu_freq_get() < 240) hal_cpu_freq(240);
#endif
	}
}

/* A42: open the next / same video file (video_start) */
void openVideo(void)
{
	if (s_vid_h >= 0) { hal_file_close(s_vid_h); s_vid_h = -1; }
	f_need_open = 0;
	f_vid_ok = 0;
	if (s_vid_n == 0 || s_open_fail >= s_vid_n) { f_quit = 1; return; }   /* nothing playable */
#ifdef FAST_PATH
	if (s_open_reason == OPEN_FIRST) s_vid_name[0] = 0;
	if (s_open_reason != OPEN_SAME) hal_storage_step("/movie", VID_EXT, s_vid_name, s_open_reason == OPEN_FIRST ? 1 : s_vid_dir, s_vid_name);
	s_pos = s_tail = 0;
	s_fend = 1;
	s_ff = 0;
#else
	if (s_open_reason == OPEN_FIRST) s_vid_pos = 0;
	else if (s_open_reason == OPEN_NEXT) s_vid_pos = (s_vid_pos + s_vid_dir + s_vid_n) % s_vid_n;
#endif
	snprintf(s_vid_path, sizeof s_vid_path, "/movie/%.47s", VID_NAME);
	s_vid_h = hal_file_open(s_vid_path);
#ifndef FAST_PATH
	s_tail = 0;
	s_scan = 0;
#endif
	s_open_reason = OPEN_NEXT;
#ifdef P5_FIXED_MHZ
	hal_cpu_freq(P5_FIXED_MHZ);         /* the experiment holds the clock; nothing else may move it */
#endif
#ifdef CMP_SERIAL
	if (g_fix_mhz) hal_cpu_freq(g_fix_mhz);
#endif
#ifdef P5_LOG
	s_p5_clipk = 0;
#endif
#ifdef VID_TIMEBASE
	vidPaceCarry();                  /* the clip that just ended joins the P5 totals */
	s_vid_t0 = 0;                    /* each clip carries its own time base */
	s_vid_frame = 0;
	s_vid_slack = 300u / (VID_FPS ? VID_FPS : 1u);     /* 30 % of a period: A61 leaves the clock alone until a frame is measured */
	s_vid_slack_k = 0;
#endif
#ifdef FAST_PATH
	f_vid_slack = f_vid_behind = 0;
	if (s_vid_h >= 0 && !workOpen()) { hal_file_close(s_vid_h); s_vid_h = -1; }
#endif
	if (s_vid_h >= 0) {
		f_vid_ok = 1;
		hal_log("[A4] open %s", s_vid_path);
#ifdef P5_LOG
		hal_log("[C] %d MHz %d C", hal_cpu_freq_get(), hal_temp_c());
#endif
	} else {
		s_open_fail++;
		hal_log("[A4] cannot open %s", s_vid_path);
	}
}

#ifdef FAST_PATH
/* A43: come to the next picture of the film.  What is left of the one before (nothing after it was shown, all of it when it
 * was too late) is passed over, one read of the file per scan; the picture itself is read by A51 and A52 while they decode. */
void extractFrame(void)
{
	f_frame_ready = 0;
	f_eof = 0;
	if (s_vid_h < 0) { f_eof = 1; return; }
	s_src_h = s_vid_h;
	s_src_film = 1;
	if (!s_fend) s_pos += (int)upto_eoi(s_wk->stream + s_pos, (size_t)(s_tail - s_pos));
	if (s_pos == s_tail) {
		if (refill()) return;                        /* seen at the next scan */
		f_eof = 1;
		s_open_reason = g_media_cfg.switch_flag ? OPEN_NEXT : OPEN_SAME;
		return;
	}
	s_fend = s_ff = 0;
	g_jpg = NULL;
	g_jpg_tag = VID_NAME;
	f_frame_ready = 1;
	s_open_fail = 0;
}
#else
/* A43: extract one JPEG frame (EOI search, readJpegFromFile).
 * One read of EACH_READ_SIZE per scan; the step stays active until a frame is
 * complete (GRAFCET waiting semantics) or the file ends.
 * Fix: the original returned the size of a frame larger than JPEG_BUFFER_SIZE
 * without copying it, so the decoder ran on stale data; such frames are dropped. */
void extractFrame(void)
{
	int pos, n, flen;
	f_frame_ready = 0;
	f_eof = 0;
	if (s_vid_h < 0) { f_eof = 1; return; }
	for (pos = s_scan; pos + 1 < s_tail; pos++) {
		if (s_stream[pos] == 0xFF && s_stream[pos + 1] == 0xD9) {
			flen = pos + 2;
			if (flen <= JPEG_BUFFER_SIZE) {
				memcpy(s_frame, s_stream, (size_t)flen);
				g_jpg = s_frame;
				g_jpg_len = (size_t)flen;
				g_jpg_tag = VID_NAME;
				f_frame_ready = 1;
#ifndef VID_TIMEBASE
				f_decode_req = 1;        /* without a time base: decode at once (original) */
#ifdef P5_LOG
				s_p5_k = s_p5_clipk++;
#endif
#endif
				s_open_fail = 0;
			} else {
				g_dropped_frames++;
			}
			memmove(s_stream, s_stream + flen, (size_t)(s_tail - flen));
			s_tail -= flen;
			s_scan = 0;
			return;
		}
	}
	s_scan = s_tail > 0 ? s_tail - 1 : 0;
	if (s_tail + EACH_READ_SIZE > MOVIE_BUFFER_SIZE) { s_tail = 0; s_scan = 0; }  /* oversize: discard */
	n = hal_file_read(s_vid_h, s_stream + s_tail, EACH_READ_SIZE);
	if (n <= 0) {
		f_eof = 1;
		s_open_reason = g_media_cfg.switch_flag ? OPEN_NEXT : OPEN_SAME;
		return;
	}
	s_tail += n;
}
#endif

/* A44: lower the CPU clock after a period without gestures (lines 223-235) */
void adjustCpuFreq(void)
{
	uint32_t idle = hal_millis() - s_trigger_ms;
	int f = hal_cpu_freq_get();
#ifndef P5_FIXED_MHZ
	if (f > 80 && g_media_cfg.power_flag == 0) {
		if (f > 160 && idle >= 90000u) hal_cpu_freq(160);
		else if (f > 80 && idle >= 120000u) hal_cpu_freq(80);
	}
#else
	(void)idle; (void)f;
#endif
	g_stats.frames++;
}

#ifdef VID_TIMEBASE
/* A46: is the frame A43 is holding due yet?  Early: no transition of 46 is true, so the step
 * waits (the idle time it creates is what A61 spends on a lower clock).  Late: the frame is read
 * and not decoded.  Due: A5 gets it.  The original had no such step - it decoded whatever came
 * next as fast as the CPU allowed, so a lower clock turned the clip into slow motion (§5 P5). */
void frameDue(void)
{
	uint32_t now = hal_millis(), elapsed;
	int r;
	f_vid_due = f_vid_late = 0;
	if (s_vid_t0 == 0) s_vid_t0 = now ? now : 1;        /* the first frame starts the clip's clock */
	elapsed = now - s_vid_t0;
	r = vid_pace(elapsed, s_vid_frame, VID_FPS);
	if (s_vid_frame != s_vid_slack_k) {
		uint32_t left = vid_slack_ms(elapsed, s_vid_frame, VID_FPS);
		s_vid_slack_k = s_vid_frame;
#ifdef FAST_PATH
		if ((uint64_t)elapsed * VID_FPS > (uint64_t)s_vid_frame * 1000u + 500u) f_vid_behind = 1;      /* in thousandths of a frame */
		if (f_vid_slack && left > s_vid_slack) left = s_vid_slack;       /* the worst frame since A61 last looked */
		f_vid_slack = 1;
#endif
		s_vid_slack = left;
	}
	if (r == VP_EARLY) { g_stats.vid_waits++; return; }
	s_vid_frame++;
	if (r == VP_LATE) {
		f_vid_late = 1;
		g_stats.vid_skipped++;
#ifdef P5_LOG
		hal_log("[D] %u", (unsigned)(s_vid_frame - 1));
#endif
		return;
	}
#ifdef P5_LOG
	s_p5_k = s_vid_frame - 1;
#endif
	f_vid_due = 1;
	f_decode_req = 1;
	if (s_vid_shown == 0) s_vid_first = now; else s_vid_last = now;
	s_vid_shown++;
	g_stats.frames++;
}

/* P5: what the time base did, for tools/check_p5.py and the K10 log.  The span is measured from
 * a clip's first shown frame to its last, so neither the app being left nor the time before the
 * first frame counts; speed = frames shown over the frames the clip's own rate asks for in that
 * span (1.00 = real time, < 1 slow motion, > 1 fast forward). */
void vidPaceCarry(void)
{
	if (s_vid_shown > 1) {
		s_vid_ms_all += s_vid_last - s_vid_first;
		s_vid_frames_all += s_vid_shown - 1;
	}
	s_vid_shown = 0;
	s_vid_first = s_vid_last = 0;
}

void vidPaceReport(char *out, int max)
{
	uint32_t played = s_vid_ms_all + (s_vid_shown > 1 ? s_vid_last - s_vid_first : 0);
	uint32_t shown = s_vid_frames_all + (s_vid_shown > 1 ? s_vid_shown - 1 : 0);
	uint32_t want = (uint32_t)((uint64_t)played * VID_FPS / 1000u);
	/* speed = how fast the CLIP moved (shown plus the frames whose slot had passed) against real
	 * time; drawn = how many of them reached the panel.  Before A46 the two are the same number,
	 * because nothing was ever skipped - that is exactly why a slow decoder stretched the clip. */
	int sp = want ? (int)((uint64_t)(shown + g_stats.vid_skipped) * 1000u / want) : 0;
	int dr = want ? (int)((uint64_t)shown * 1000u / want) : 0;
	snprintf(out, (size_t)max, "vid_pace: fps=%u frames=%u skipped=%u waits=%u played_ms=%u speed=%d.%03d drawn=%d.%03d",
	         (unsigned)VID_FPS, (unsigned)shown, (unsigned)g_stats.vid_skipped,
	         (unsigned)g_stats.vid_waits, (unsigned)played, sp / 1000, sp % 1000, dr / 1000, dr % 1000);
}

/* A61 (G6): the only owner of the CPU clock.  While a clip plays the decision comes from the time
 * left before the next frame is due, otherwise from the idle time as the original did; a hot chip
 * always goes down.  The original put this inside the video loop (A44) and looked only at the idle
 * time, so it slowed the clip down without knowing a clip was playing at all. */
void chooseCpuFreq(void)
{
	int f = hal_cpu_freq_get(), want = f, t = hal_temp_c();
	uint32_t period = 1000u / (VID_FPS ? VID_FPS : 1u);
	int playing = (g_app == APP_MEDIA) && (s_vid_h >= 0);
	s_clk_ms = hal_millis();
	if (t >= VID_TEMP_HOT) {
		want = 80;
	} else if (playing) {
#ifdef FAST_PATH
		int low = f > 160 ? 160 : 80;
		uint32_t busy = period > s_vid_slack ? period - s_vid_slack : 0;
		if (!f_vid_slack) want = f;                  /* nothing measured since the last look */
		else if (f_vid_behind) {                       /* this clock is not enough for this film: one up, and not below it again */
			if (f < 240 && s_clk_floor <= f) s_clk_floor = f < 160 ? 160 : 240;
			if (f < s_clk_floor) want = s_clk_floor;
			f_vid_behind = 0;
		} else if (f > s_clk_floor && busy * (uint32_t)f <= period * (uint32_t)low) want = low;      /* would still fit one down */
		f_vid_slack = 0;
#else
		if (s_vid_slack * 100u < period * 15u) want = 240;              /* barely keeping up */
		else if (s_vid_slack * 100u > period * 45u) want = f > 160 ? 160 : 80;
#endif
	} else if (g_media_cfg.power_flag == 0) {
#ifdef FAST_PATH
		want = hal_millis() - s_wake_ms < 1000u ? 240 : 80;      /* a still picture needs no clock at all */
#else
		uint32_t idle = hal_millis() - s_trigger_ms;
		if (f > 160 && idle >= 90000u) want = 160;
		else if (f > 80 && idle >= 120000u) want = 80;
#endif
	}
#ifdef P5_FIXED_MHZ
	want = f;
#endif
#ifdef CMP_SERIAL
	if (g_fix_mhz) want = f;
#endif
	if (want != f) {
		hal_cpu_freq(want);
		hal_log("[A61] cpu %d -> %d MHz (%s, slack %u ms, %d C)", f, want,
		        playing ? "playing" : "idle", (unsigned)s_vid_slack, t);
	}
}
#endif

/* ================================================================ A5 */
#define PROF_T0() uint32_t _t0 = cyc_now()
#define PROF_T1(i) g_prof[i] += cyc_delta(_t0, cyc_now())

/* A51: parse JPEG header, allocate tables (jd_prepare) */
void parseHeader(void)
{
#ifdef CMP_SERIAL
	g_cmp_us = hal_cmp_us();
#endif
	JRESULT rc;
	PROF_T0();
	f_decode_req = 0;                                /* request accepted */
#ifdef FAST_PATH
	if (!workOpen()) { f_hdr_ok = 0; g_stats.decode_errors++; srcClose(); return; }
#endif
	s_src.p = g_jpg; s_src.len = g_jpg_len; s_src.pos = 0;
	s_jd.swap = 0;
	rc = jd_prepare(&s_jd, in_mem, s_pool, sizeof s_pool, &s_src);
	f_hdr_ok = (rc == JDR_OK && s_jd.width <= 240 && s_jd.height <= 240);
#ifdef HW_ACCEL
	f_hdr_ok = f_hdr_ok && s_jd.msx == 2 && s_jd.msy == 2 && s_jd.ncomp == 3;  /* accelerator: H2V2 only */
#endif
#ifdef FAST_PATH
	s_band = NULL;
	s_fast = f_hdr_ok && fd_ok(&s_jd) && s_jd.height <= FD_STRIDE;
	s_yuv = (jd_yuv_t *)(((uintptr_t)s_jd.mcubuf + 15) & ~(uintptr_t)15);
	if (!s_fast) memset(s_seen_ok, 0, sizeof s_seen_ok);        /* drawn the ordinary way: what the panel shows is not tracked */
#endif
	if (f_hdr_ok) jd_stage_begin(&s_jd, &s_st, 0);
	else { g_stats.decode_errors++; hal_log("[A5] header error %d (%s)", (int)rc, g_jpg_tag); }
#ifdef FAST_PATH
	if (!f_hdr_ok) { srcClose(); workClose(); }
#endif
	PROF_T1(0);
}

/* A52: huffman decode + de-quantize one MCU */
void entropyDecode(void)
{
	JRESULT rc;
	PROF_T0();
#ifdef FAST_PATH
	rc = s_fast ? fd_entropy(&s_st, &s_fi) : jd_stage_entropy(&s_st);
	if (rc != JDR_OK && s_band) { hal_lcd_band_send(s_st.y, s_ch0, s_ch1); s_band = NULL; }    /* what was decoded before the error is still shown */
#else
	rc = jd_stage_entropy(&s_st);
#endif
	f_ent_ok = (rc == JDR_OK);
	if (!f_ent_ok) { g_stats.decode_errors++; hal_log("[A5] stream error %d (%s)", (int)rc, g_jpg_tag); }
#ifdef FAST_PATH
	if (!f_ent_ok) { srcClose(); workClose(); }
#endif
#ifdef HW_ACCEL
	f_hw_done = 0;                                   /* branch flags of the AND that follows */
	f_pref_done = 0;
	s_has_next = 0;
#endif
	PROF_T1(1);
}

/* A53: IDCT of the MCU blocks */
void inverseDct(void)
{
	PROF_T0();
#ifdef FAST_PATH
	if (s_fast) { if (!s_fi.flat) fd_idct(&s_st, &s_fi, s_yuv); }
	else
#endif
	jd_stage_idct(&s_st);
	PROF_T1(2);
}

/* A54: YCbCr -> RGB565.  With FAST_COLOR the per-pixel arithmetic of TJpgDec's mcu_color()
 * is replaced by three table reads (core/fastcolor.c); the result is bit-exact, so the pixel
 * hashes of every configuration must stay as they are. */
void colorConvert(void)
{
	PROF_T0();
#ifdef FAST_PATH
	if (s_fast) {                            /* straight into the strip the display sends; a flat MCU the panel already shows is not a change */
		int k = s_st.y / 16 * MCU_ROW + s_st.x / 16, same = 0;
		uint16_t *o;
		if (!s_band) { s_band = hal_lcd_band(); s_ch0 = FD_STRIDE; s_ch1 = 0; }
		o = s_band + s_st.x;
		if (s_fi.flat) {
			uint16_t v[4];
			fd_flat(&s_st, v);
			fd_fill(v, o);
			same = s_seen_ok[k] && memcmp(v, s_seen[k], sizeof v) == 0;
			memcpy(s_seen[k], v, sizeof v);
		} else fd_color(s_yuv, o);
		s_seen_ok[k] = s_fi.flat;
		if (!same) { if (s_st.x < s_ch0) s_ch0 = s_st.x; s_ch1 = s_st.x + 16; }
		PROF_T1(3);
		return;
	}
#endif
#ifdef FAST_COLOR
	if (fc_ok(&s_jd)) {
		fc_mcu(s_jd.mcubuf, (uint16_t *)s_jd.workbuf);
		s_st.rect.left = s_st.x;
		s_st.rect.top = s_st.y;
		s_st.rect.right = s_st.x + 15;
		s_st.rect.bottom = s_st.y + 15;
		s_st.empty = 0;
	} else
#endif
	jd_stage_color(&s_st);
	PROF_T1(3);
}

/* A55: send the MCU to the LCD and move to the next MCU */
void pushBlock(void)
{
	const JRECT *r = &s_st.rect;
	PROF_T0();
#ifdef FAST_PATH
	if (s_fast) {
		if (s_st.x + 16 >= FD_STRIDE) { hal_lcd_band_send(s_st.y, s_ch0, s_ch1); s_band = NULL; }
	} else
#endif
	if (!s_st.empty)
		hal_lcd_push(r->left, r->top, r->right - r->left + 1, r->bottom - r->top + 1, (const uint16_t *)s_jd.workbuf);
	g_stats.mcus++;
	f_mcu_left = jd_stage_advance(&s_st);
#ifdef STRIP_SCAN
	f_row_done = s_st.x == 0;
#endif
	if (!f_mcu_left) {
		hal_lcd_frame_done(g_jpg_tag);
#ifdef FAST_PATH
		srcClose();
		workClose();
#endif
#ifdef CMP_SERIAL
		if (g_app == APP_MEDIA) hal_log("[F] %u %.2f 0", (unsigned)s_p5_k, (hal_cmp_us() - g_cmp_us) / 1000.0);
#elif defined(P5_LOG)
		if (g_app == APP_MEDIA) hal_log("[F] %u", (unsigned)s_p5_k);
#endif
	}
	PROF_T1(4);
}

#ifdef HW_ACCEL
/* 53': hold START high; FINISH -> hw_done (level handshake of the accelerator) */
void hwPixelPipe(void)
{
	PROF_T0();
	if (!f_hw_done) {
		hw_pp_load((const int32_t (*)[64])s_st.coef, s_st.mode);
		hw_pp_start(1);
		f_hw_done = hw_pp_finish();
	}
	PROF_T1(5);
}

/* 54': entropy decode of the next MCU while the accelerator works (runs once) */
void entropyPrefetch(void)
{
	JRESULT rc;
	JSTAGE probe;
	PROF_T0();
	if (!f_pref_done) {
		probe = s_st;
		if (jd_stage_advance(&probe)) {
			s_next = probe;
			rc = jd_stage_entropy(&s_next);
			f_pref_ok = (rc == JDR_OK);
			s_has_next = 1;
		} else {
			f_pref_ok = 1;                           /* last MCU: nothing to fetch */
			s_has_next = 0;
		}
		f_pref_done = 1;
	}
	PROF_T1(1);
}

/* 55': read PIX RAM, release START, promote the prefetched MCU */
void pushBlockHw(void)
{
	PROF_T0();
	hal_lcd_push(s_st.x, s_st.y, 16, 16, hw_pp_pixels());
	hw_pp_start(0);
	g_stats.mcus++;
	f_hw_done = 0;
	f_pref_done = 0;
	f_mcu_left = s_has_next;
	if (s_has_next) s_st = s_next;
	s_has_next = 0;
	if (!f_mcu_left) hal_lcd_frame_done(g_jpg_tag);
	PROF_T1(4);
}
#endif
