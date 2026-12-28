/* viewer.h - JPEG image viewer shared by the photo album and the slideshow (CR1).
 *
 * One viewer shows the .jpg / .jpeg files of a folder in name order:
 *   TURN_RIGHT: next image, TURN_LEFT: previous image, RETURN: back to the menu,
 *   auto-play: next image 'interval' ms after the last one was shown, wrapping around.
 * keep_dir = 1: auto-play goes in the direction of the last turn (album, as the original)
 * keep_dir = 0: auto-play always goes forward (slideshow)
 * Images are decoded straight from the file (512-byte reads), no whole-file buffer.
 */
#ifndef VIEWER_H
#define VIEWER_H
#include <stdint.h>
#include "../platform/hal.h"
#include "gesture.h"

typedef struct {
	/* configuration */
	const char *name;          /* log prefix, e.g. "album"                     */
	const char *what;          /* noun for "no <what> in <dir>", e.g. "photo"   */
	const char *dir;           /* folder, e.g. "/image"                         */
	const char *tag, *tag_err; /* hal_lcd_frame_done() tags                     */
	uint32_t interval;         /* auto-play interval in ms (0 = off)            */
	int keep_dir;
	/* state */
	char names[HAL_MAX_FILES][HAL_NAME_LEN];
	int n, idx, dir_step;
	uint32_t shown_ms;
} viewer_t;

int  viewer_init(viewer_t *v);                       /* 0 = running, <0 no image  */
int  viewer_process(viewer_t *v, act_t act, uint32_t now);   /* 1 = exit app      */
void viewer_exit(viewer_t *v);

#endif
