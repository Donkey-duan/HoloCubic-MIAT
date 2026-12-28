/* vidpace.h - the video time base of A46 (G4) and the slack A61 (G6) uses.
 * Pure arithmetic on a virtual or real millisecond clock, so it can be tested alone.
 * The original has none of this: it decoded every frame as fast as the CPU allowed,
 * so lowering the clock turned the clip into slow motion (report §5, P5). */
#ifndef VIDPACE_H
#define VIDPACE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { VP_EARLY = 0, VP_DUE = 1, VP_LATE = 2 };

/* Which frame should be on screen after elapsed_ms of a clip of fps frames per second,
 * when frame `frame` (0-based) is the one held and not yet decoded. */
int vid_pace(uint32_t elapsed_ms, uint32_t frame, uint32_t fps);

/* Milliseconds left until `frame` is due (0 when it is due or late). */
uint32_t vid_slack_ms(uint32_t elapsed_ms, uint32_t frame, uint32_t fps);

#ifdef __cplusplus
}
#endif
#endif
