/* app_video.c - MJPEG player: the .mjpeg files of /movie, 240x240 at VIDEO_FPS
 * (reverse-engineered from app/media_player/media_player.cpp + mjpeg_decoder.cpp)
 *   TURN_RIGHT / TURN_LEFT: next / previous movie; at the end of a movie the next one in the
 *   direction of the last turn starts (switchFlag = 1 of the original); RETURN: menu.
 *   Power: CPU at 240 MHz on start and on every gesture; after IDLE_160_MS without gesture
 *   160 MHz, after IDLE_80_MS 80 MHz (powerFlag = 0 of the original).
 *   Frames are paced on hal_millis(): frame k is due at t0 + k * 1000 / VIDEO_FPS; when the
 *   decoder is late the schedule restarts from now (slower playback, no frame dropped).
 */
#include <stdio.h>
#include <string.h>
#include "../platform/hal.h"
#include "../platform/cmp_config.h"
#include "apps.h"
#include "display.h"
#include "mjpeg.h"

#define MOVIE_DIR "/movie"
#define FRAME_MS  (1000 / VIDEO_FPS)

static char s_names[HAL_MAX_FILES][HAL_NAME_LEN];
static int s_n, s_idx, s_dir, s_open, s_bad_in_row, s_play;   /* s_play: index of the open movie */
static uint32_t s_last_act, s_next_frame, s_shown;
static mjpeg_t s_mj;

static void movie_close(void)
{
	if (s_open) {
		hal_log("video: %s end, %u frames, %u skipped", s_names[s_play],
		        (unsigned)s_mj.frames, (unsigned)s_mj.skipped);
		mjpeg_close(&s_mj);
	}
	s_open = 0;
}

static void movie_open(uint32_t now)
{
	char path[80];
	movie_close();
	snprintf(path, sizeof path, MOVIE_DIR "/%s", s_names[s_idx]);
	s_shown = 0;
	if (mjpeg_open(&s_mj, path) != 0) {
		hal_log("video: cannot open %s", path);
		return;
	}
	s_open = 1;
	s_play = s_idx;
	s_next_frame = now;
	hal_log("video: start %s", path);
}

/* next movie in the current direction; gives up when no movie shows a frame */
static int movie_next(uint32_t now)
{
	if (s_open && s_shown == 0) s_bad_in_row++;
	else if (!s_open) s_bad_in_row++;
	else s_bad_in_row = 0;
	if (s_bad_in_row >= s_n) {
		movie_close();
		hal_log("video: no playable movie");
		return -1;
	}
	s_idx = (s_idx + s_dir + s_n) % s_n;
	movie_open(now);
	return 0;
}

static void power(uint32_t now)
{
	int f = hal_cpu_freq_get();
	if (f > 160 && (int32_t)(now - s_last_act) >= IDLE_160_MS) {
		hal_cpu_freq(160);
		hal_log("video: idle, CPU 160 MHz");
	} else if (f > 80 && (int32_t)(now - s_last_act) >= IDLE_80_MS) {
		hal_cpu_freq(80);
		hal_log("video: idle, CPU 80 MHz");
	}
}

static int video_init(uint32_t now)
{
	static const char *const ext[] = { "mjpeg", "mjpg", NULL };
	s_n = app_list(MOVIE_DIR, ext, s_names, HAL_MAX_FILES);
	if (s_n == 0) { hal_log("video: no movie in " MOVIE_DIR); return -1; }
	hal_cpu_freq(240);
	s_idx = 0; s_dir = 1; s_bad_in_row = 0; s_open = 0;
	s_last_act = now;
	movie_open(now);
	if (!s_open && movie_next(now) != 0) return -1;
	return 0;
}

static int video_process(act_t act, uint32_t now)
{
	if (act == ACT_RETURN) return 1;
	if (act != ACT_UNKNOWN) {                      /* any gesture: full speed again */
		s_last_act = now;
		if (hal_cpu_freq_get() != 240) { hal_cpu_freq(240); hal_log("video: gesture, CPU 240 MHz"); }
	}
	if (act == ACT_TURN_RIGHT || act == ACT_TURN_LEFT) {
		s_dir = act == ACT_TURN_RIGHT ? 1 : -1;
		s_bad_in_row = 0;
		s_idx = (s_idx + s_dir + s_n) % s_n;
		movie_open(now);
		if (!s_open && movie_next(now) != 0) return 1;
	}
	power(now);
	if (!s_open) return movie_next(now) != 0;

	if ((int32_t)(now - s_next_frame) >= 0) {
		const uint8_t *p;
		uint32_t len;
		int r = mjpeg_next(&s_mj, &p, &len);
		if (r == MJ_FRAME) {
			jpg_mem_t src = { p, len, 0 };
			int mcus = 0;
			jres_t jr = disp_jpeg(jpg_mem_in, &src, "video", "video_err", &mcus);
			if (jr != JR_OK)
				hal_log("video: %s frame %u: %s after %d MCUs", s_names[s_play],
				        (unsigned)s_mj.frames, jpg_err_str(jr), mcus);
			if (mcus > 0) s_shown++;
			s_next_frame += FRAME_MS;
			if ((int32_t)(hal_millis() - s_next_frame) > FRAME_MS) s_next_frame = hal_millis();
		} else if (r == MJ_SKIP) {
			hal_log("video: %s frame larger than %d bytes skipped", s_names[s_play], MJPEG_FRAME_MAX);
		} else if (r == MJ_END) {
			if (movie_next(now) != 0) return 1;     /* auto-play the next movie */
		}                                           /* MJ_AGAIN: continue next loop */
	}
	return 0;
}

static void video_exit(void)
{
	movie_close();
	hal_cpu_freq(240);
	s_n = 0;
}

const app_t g_app_video = { "video", video_init, video_process, video_exit };
