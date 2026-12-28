/* app_slide.c - slideshow (change request CR1): the .jpg files of /slide in name order,
 *   SLIDE_SWITCH_MS per slide, after the last one the first again;
 *   TURN_RIGHT: next slide, TURN_LEFT: previous slide (the 5 s restart from the manual change,
 *   the automatic order stays forward); RETURN (back tilt held): back to the menu.
 *   Menu card: /system/menu_2.jpg.
 */
#include "../platform/cmp_config.h"
#include "apps.h"
#include "viewer.h"

static viewer_t s_v = { .name = "slide", .what = "slide", .dir = "/slide", .tag = "slide",
                         .tag_err = "slide_err", .interval = SLIDE_SWITCH_MS, .keep_dir = 0 };

static int slide_init(uint32_t now) { (void)now; return viewer_init(&s_v); }
static int slide_process(act_t act, uint32_t now) { return viewer_process(&s_v, act, now); }
static void slide_exit(void) { viewer_exit(&s_v); }

const app_t g_app_slide = { "slide", slide_init, slide_process, slide_exit };
