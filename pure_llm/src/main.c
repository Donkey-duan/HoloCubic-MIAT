/* main.c - controller of the cube display (setup() / loop() of hal.h).
 *
 * Reverse-engineered from HoloCubic_AIO.cpp + sys/app_controller.cpp, reduced to the apps of the
 * project: album (card 0), video (card 1), slideshow (card 2, change request CR1); the menu wraps
 * around. loop() never blocks: every call samples the motion sensor when its 200 ms period
 * is due, then gives the action (one per sample) to the menu or to the running app.
 *   menu : TURN_LEFT -> next card, TURN_RIGHT -> previous card, GO_FORWARD -> enter app
 *   app  : the app handles the action; RETURN (or an app that cannot run) -> back to the menu
 * Safe stop: the motion sensor does not answer at start (or stops answering for 5 s), or the
 * pixel pipeline fails its self test -> red screen, 80 MHz, nothing else runs.
 */
#include "../platform/hal.h"
#include "../platform/cmp_config.h"
#include "apps.h"
#include "display.h"
#include "gesture.h"
#include "pixpipe.h"

#define IMU_FAIL_STOP 25                      /* 25 failed samples in a row = 5 s */

enum { ST_MENU, ST_APP, ST_SAFE };

static const app_t *const s_apps[] = { &g_app_album, &g_app_video, &g_app_slide };
#define N_APPS ((int)(sizeof s_apps / sizeof s_apps[0]))

static int s_state, s_cur, s_imu_fail;
static uint32_t s_next_imu;

static void safe_stop(const char *why)
{
	if (s_state == ST_APP) s_apps[s_cur]->exit();
	s_state = ST_SAFE;
	hal_log("SAFE STOP: %s", why);
	disp_card(0xF800, 0xFFFF, "safe_stop");    /* red screen, white square */
	hal_cpu_freq(80);
}

static void menu_show(void)
{
	static const char *const tag[] = { "menu0", "menu1", "menu2" };
	static const uint16_t bg[] = { 0x07E0, 0x001F, 0xFFE0 };   /* substitute cards */
	size_t len = 0;
	const uint8_t *card = hal_menu_card(s_cur, &len);
	jres_t r = JR_INP;
	if (card) {
		jpg_mem_t src = { card, len, 0 };
		int mcus = 0;
		r = disp_jpeg(jpg_mem_in, &src, tag[s_cur], tag[s_cur], &mcus);
	}
	if (r != JR_OK) {                          /* no usable card: plain coloured card */
		hal_log("menu: card %d not usable (%s)", s_cur, card ? jpg_err_str(r) : "missing");
		disp_card(bg[s_cur], 0xFFFF, tag[s_cur]);
	}
	hal_log("menu: %s", s_apps[s_cur]->name);
}

void setup(void)
{
	int16_t acc[3], gyr[3];
	int r;
	hal_log("cube: start (album / video / slide, IMU %d ms, album %d ms, video %d fps, slide %d ms)",
	        IMU_PERIOD_MS, PIC_SWITCH_MS, VIDEO_FPS, SLIDE_SWITCH_MS);
	hal_backlight(100);
	hal_cpu_freq(240);
	gesture_reset();
	s_state = ST_MENU;
	s_cur = 0;
	if (hal_imu_read(acc, gyr) < 0) { safe_stop("motion sensor not found"); return; }
	if ((r = pp_drv_init()) != 0) { safe_stop("pixel pipeline self test failed"); return; }
	menu_show();
	s_next_imu = hal_millis();                 /* first sample in the first loop() */
}

static act_t sample(uint32_t now)
{
	int16_t acc[3], gyr[3];
	act_t a;
	if ((int32_t)(now - s_next_imu) < 0) return ACT_UNKNOWN;
	s_next_imu += IMU_PERIOD_MS;
	if ((int32_t)(now - s_next_imu) >= 0) s_next_imu = now + IMU_PERIOD_MS;   /* fell behind */
	if (hal_imu_read(acc, gyr) < 0) {
		if (s_imu_fail++ == 0) hal_log("imu: read error");
		if (s_imu_fail >= IMU_FAIL_STOP) safe_stop("motion sensor lost");
		return ACT_UNKNOWN;
	}
	s_imu_fail = 0;
	a = gesture_update(acc);
	if (a != ACT_UNKNOWN && a != ACT_SHAKE) hal_log("gesture: %s", gesture_name(a));
	return a;
}

void loop(void)
{
	uint32_t now;
	act_t act;
	if (s_state == ST_SAFE) return;
	now = hal_millis();
	act = sample(now);
	if (s_state == ST_SAFE) return;

	if (s_state == ST_MENU) {
		if (act == ACT_TURN_LEFT || act == ACT_TURN_RIGHT) {
			s_cur = (s_cur + (act == ACT_TURN_LEFT ? 1 : N_APPS - 1)) % N_APPS;
			menu_show();
		} else if (act == ACT_GO_FORWARD) {
			hal_log("app: enter %s", s_apps[s_cur]->name);
			if (s_apps[s_cur]->init(now) == 0) {
				s_state = ST_APP;
			} else {
				hal_log("app: %s cannot run, back to menu", s_apps[s_cur]->name);
				s_apps[s_cur]->exit();
				menu_show();
			}
		}
	} else if (s_apps[s_cur]->process(act, now) != 0) {
		hal_log("app: exit %s", s_apps[s_cur]->name);
		s_apps[s_cur]->exit();
		s_state = ST_MENU;
		menu_show();
	}
}
