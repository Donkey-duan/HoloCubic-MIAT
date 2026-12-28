/* test_vidpace.c - the video time base (A46) and the slack the clock service reads (A61).
 * usage: build/test_vidpace.exe   -> last line "failed=0" */
#include <stdio.h>
#include "../core/vidpace.h"

static int fails;
static void check(const char *name, int ok, long got, long want)
{
	printf("%s %s", ok ? "PASS" : "FAIL", name);
	if (!ok) printf("  got %ld want %ld", got, want);
	printf("\n");
	fails += !ok;
}
static void eq(const char *name, long got, long want) { check(name, got == want, got, want); }

int main(void)
{
	/* 20 fps: one frame every 50 ms */
	eq("frame 0 at 0 ms is due", vid_pace(0, 0, 20), VP_DUE);
	eq("frame 1 at 0 ms is early", vid_pace(0, 1, 20), VP_EARLY);
	eq("frame 1 at 49 ms is early", vid_pace(49, 1, 20), VP_EARLY);
	eq("frame 1 at 50 ms is due", vid_pace(50, 1, 20), VP_DUE);
	eq("frame 1 at 99 ms is still due (its own slot)", vid_pace(99, 1, 20), VP_DUE);
	eq("frame 1 at 100 ms is late", vid_pace(100, 1, 20), VP_LATE);
	eq("frame 1 at 5 s is late", vid_pace(5000, 1, 20), VP_LATE);

	/* slack: how long until this frame may be decoded */
	eq("slack of frame 1 at 0 ms", (long)vid_slack_ms(0, 1, 20), 50);
	eq("slack of frame 1 at 30 ms", (long)vid_slack_ms(30, 1, 20), 20);
	eq("slack of a due frame is 0", (long)vid_slack_ms(50, 1, 20), 0);
	eq("slack of a late frame is 0", (long)vid_slack_ms(500, 1, 20), 0);
	eq("slack of frame 100 at 1 s", (long)vid_slack_ms(1000, 100, 20), 4000);

	/* 25 fps clip: 40 ms per frame */
	eq("25 fps frame 2 at 79 ms is early", vid_pace(79, 2, 25), VP_EARLY);
	eq("25 fps frame 2 at 80 ms is due", vid_pace(80, 2, 25), VP_DUE);

	/* long clip: no overflow at 20 fps after an hour (72,000 frames) */
	eq("frame 72000 at 1 h is due", vid_pace(3600000u, 72000u, 20), VP_DUE);
	eq("frame 71999 at 1 h is late", vid_pace(3600000u, 71999u, 20), VP_LATE);

	/* a silly fps must not divide by zero or hang */
	eq("fps 0 never waits", vid_pace(10, 5, 0), VP_DUE);

	printf("failed=%d\n", fails);
	return fails != 0;
}
