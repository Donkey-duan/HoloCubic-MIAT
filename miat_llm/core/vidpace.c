/* vidpace.c - see vidpace.h. No floating point and no 32-bit overflow: a 20 fps clip
 * reaches frame 72,000 after an hour and elapsed_ms * fps would wrap at about 59 s. */
#include "vidpace.h"

/* the frame that should be on screen after elapsed_ms (floor) */
static uint32_t due_frame(uint32_t elapsed_ms, uint32_t fps)
{
	return (uint32_t)((uint64_t)elapsed_ms * fps / 1000u);
}

int vid_pace(uint32_t elapsed_ms, uint32_t frame, uint32_t fps)
{
	uint32_t d;
	if (fps == 0) return VP_DUE;              /* no time base known: decode at once, as before */
	d = due_frame(elapsed_ms, fps);
	if (frame > d) return VP_EARLY;           /* its slot has not come: wait (A46 stays) */
	if (frame < d) return VP_LATE;            /* its slot has passed: read it, do not decode */
	return VP_DUE;
}

uint32_t vid_slack_ms(uint32_t elapsed_ms, uint32_t frame, uint32_t fps)
{
	uint64_t start;
	if (fps == 0) return 0;
	start = (uint64_t)frame * 1000u / fps;    /* when this frame is due */
	return start > (uint64_t)elapsed_ms ? (uint32_t)(start - elapsed_ms) : 0;
}
