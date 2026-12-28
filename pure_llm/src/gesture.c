/* gesture.c - see gesture.h */
#include "gesture.h"

#define HIST 5
#define TH_TURN  4000
#define TH_SHAKE 1000
#define TH_TILT  5000

static act_t s_hist[HIST];
static int s_ind;

void gesture_reset(void)
{
	for (int i = 0; i < HIST; i++) s_hist[i] = ACT_UNKNOWN;
	s_ind = HIST - 1;
}

act_t gesture_update(const int16_t acc[3])
{
	act_t a = ACT_UNKNOWN, out;
	int second, third;
	/* left / right first: it hides the forward / backward axis */
	if (acc[1] > TH_TURN) a = ACT_TURN_LEFT;
	else if (acc[1] < -TH_TURN) a = ACT_TURN_RIGHT;
	else if (acc[1] > TH_SHAKE || acc[1] < -TH_SHAKE) a = ACT_SHAKE;
	if (a == ACT_UNKNOWN) {
		if (acc[0] > TH_TILT) a = ACT_UP;
		else if (acc[0] < -TH_TILT) a = ACT_DOWN;
		/* the original also tested a stale copy of acc[0] for SHAKE; that copy is
		 * never written, so the test is always false and is left out here */
	}
	s_ind = (s_ind + 1) % HIST;
	s_hist[s_ind] = a;
	out = a;                                           /* short action */
	second = (s_ind + HIST - 1) % HIST;
	third = (s_ind + HIST - 2) % HIST;
	if (s_hist[s_ind] == s_hist[second] && s_hist[second] == s_hist[third]) {
		int hold = 0;
		if (a == ACT_UP) { out = ACT_GO_FORWARD; hold = 1; }
		else if (a == ACT_DOWN) { out = ACT_RETURN; hold = 1; }
		if (hold) { s_hist[second] = ACT_UNKNOWN; s_hist[third] = ACT_UNKNOWN; }
	}
	return out;
}

const char *gesture_name(act_t a)
{
	static const char *const n[] = { "TURN_RIGHT", "RETURN", "TURN_LEFT", "UP", "DOWN",
	                                 "GO_FORWARD", "SHAKE", "UNKNOWN" };
	return (unsigned)a <= ACT_UNKNOWN ? n[a] : "?";
}
