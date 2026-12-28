/* apps.h - application interface used by the controller (main.c).
 * Mirrors APP_OBJ of the original firmware: init / process / exit. */
#ifndef APPS_H
#define APPS_H
#include <stdint.h>
#include "gesture.h"

typedef struct {
	const char *name;
	int  (*init)(uint32_t now);                 /* 0 = running, <0 = cannot start   */
	int  (*process)(act_t act, uint32_t now);   /* 0 = keep running, 1 = exit app   */
	void (*exit)(void);
} app_t;

extern const app_t g_app_album;   /* menu card 0 */
extern const app_t g_app_video;   /* menu card 1 */
extern const app_t g_app_slide;   /* menu card 2 (CR1) */

/* lists dir, keeps the names whose extension matches one of exts ("jpg", ...);
 * returns the count (sorted by the platform) */
int app_list(const char *dir, const char *const *exts, char names[][48], int max);

#endif
