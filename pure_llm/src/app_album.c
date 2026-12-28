/* app_album.c - photo album: the .jpg files of /image (reverse-engineered from app/picture/picture.cpp)
 *   TURN_RIGHT: next photo, TURN_LEFT: previous photo; the auto-play keeps the direction of
 *   the last turn (as the original); auto-play every PIC_SWITCH_MS after a photo is shown;
 *   RETURN: back to the menu. The logic is the shared viewer (viewer.c).
 */
#include "../platform/cmp_config.h"
#include "apps.h"
#include "viewer.h"

static viewer_t s_v = { .name = "album", .what = "photo", .dir = "/image", .tag = "photo",
                         .tag_err = "photo_err", .interval = PIC_SWITCH_MS, .keep_dir = 1 };

static int album_init(uint32_t now) { (void)now; return viewer_init(&s_v); }
static int album_process(act_t act, uint32_t now) { return viewer_process(&s_v, act, now); }
static void album_exit(void) { viewer_exit(&s_v); }

const app_t g_app_album = { "album", album_init, album_process, album_exit };
