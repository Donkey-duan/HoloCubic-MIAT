/* scenario.c - test scenario T1..T9 (see report, chapter 6) */
#include "scenario.h"
#include "miat_sys.h"

typedef struct { uint16_t first, last; ActType tilt; const char *label; } Step;

/* Tilt directions as seen by A12: ay > 4000 TURN_LEFT, ay < -4000 TURN_RIGHT,
 * ax > 5000 UP, ax < -5000 DOWN; three UP (DOWN) samples in a row = GO_FORWARD (RETURN). */
#if defined(IDLE_VIDEO)
/* P5 bench: enter the video app, then leave the cube untouched for about 6 minutes
 * (1800 samples of the 200 ms timer), so the idle downclock (90 s, 120 s) shows */
static const Step k_steps[] = {
	{  3,  3, ACT_TURN_LEFT,  "I1 menu: Picture -> Media" },
	{  6,  8, ACT_UP,         "I2 hold UP: enter Media, then untouched" },
};
#define LAST_SAMPLE 1800
#else
#define LAST_SAMPLE 96
static const Step k_steps[] = {
	{  3,  3, ACT_TURN_LEFT,  "T1 menu: Picture -> Media" },
	{  6,  6, ACT_TURN_RIGHT, "T2 menu: Media -> Picture" },
	{  9, 11, ACT_UP,         "T3 hold UP: enter Picture" },
	{ 20, 20, ACT_TURN_RIGHT, "T4 next photo" },
	{ 25, 25, ACT_TURN_LEFT,  "T5 previous photo" },
	{ 45, 47, ACT_DOWN,       "T6 hold DOWN: back to menu" },
	{ 52, 52, ACT_TURN_LEFT,  "T7 menu: Picture -> Media" },
	{ 56, 58, ACT_UP,         "T8 hold UP: enter Media" },
	{ 75, 75, ACT_TURN_RIGHT, "T9 next video" },
	{ 90, 92, ACT_DOWN,       "T10 hold DOWN: back to menu" },
};
#endif
#define NSTEP (sizeof k_steps / sizeof k_steps[0])

void scenario_accel(uint32_t n, int16_t acc[3])
{
	unsigned i;
	acc[0] = 0; acc[1] = 0; acc[2] = 16384;        /* at rest: 1 g on z */
	for (i = 0; i < NSTEP; i++) {
		if (n < k_steps[i].first || n > k_steps[i].last) continue;
		switch (k_steps[i].tilt) {
		case ACT_TURN_LEFT:  acc[1] = 6000;  break;
		case ACT_TURN_RIGHT: acc[1] = -6000; break;
		case ACT_UP:         acc[0] = 6000;  break;
		case ACT_DOWN:       acc[0] = -6000; break;
		default: break;
		}
	}
}

uint32_t scenario_last_sample(void) { return LAST_SAMPLE; }

const char *scenario_label(uint32_t n)
{
	unsigned i;
	for (i = 0; i < NSTEP; i++)
		if (n == k_steps[i].first) return k_steps[i].label;
	return 0;
}

