/* viewer.c - see viewer.h (the logic of the original album, app/picture/picture.cpp,
 * made reusable for the slideshow of CR1) */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "apps.h"
#include "display.h"
#include "viewer.h"

int app_list(const char *dir, const char *const *exts, char names[][48], int max)
{
	char all[HAL_MAX_FILES][HAL_NAME_LEN];
	int n = hal_storage_list(dir, all, HAL_MAX_FILES), k = 0;
	for (int i = 0; i < n && k < max; i++) {
		const char *dot = strrchr(all[i], '.');
		if (!dot) continue;
		for (const char *const *e = exts; *e; e++) {
			const char *a = dot + 1, *b = *e;
			while (*a && *b && tolower((unsigned char)*a) == *b) { a++; b++; }
			if (!*a && !*b) { strcpy(names[k++], all[i]); break; }
		}
	}
	return k;
}

typedef struct { int fh; } file_src_t;

static size_t file_in(void *ctx, uint8_t *buf, size_t n)
{
	file_src_t *f = (file_src_t *)ctx;
	uint8_t skip[64];
	size_t got = 0;
	if (buf) {
		while (got < n) {
			int r = hal_file_read(f->fh, buf + got, (int)(n - got));
			if (r <= 0) break;
			got += (size_t)r;
		}
		return got;
	}
	while (got < n) {                          /* skip: read and drop */
		size_t c = n - got < sizeof skip ? n - got : sizeof skip;
		int r = hal_file_read(f->fh, skip, (int)c);
		if (r <= 0) break;
		got += (size_t)r;
	}
	return got;
}

static void show(viewer_t *v)
{
	char path[80];
	file_src_t src;
	int mcus = 0;
	jres_t r;
	snprintf(path, sizeof path, "%s/%s", v->dir, v->names[v->idx]);
	src.fh = hal_file_open(path);
	if (src.fh < 0) {
		hal_log("%s: cannot open %s", v->name, path);
	} else {
		r = disp_jpeg(file_in, &src, v->tag, v->tag_err, &mcus);
		hal_file_close(src.fh);
		if (r != JR_OK) hal_log("%s: %s: %s after %d MCUs", v->name, path, jpg_err_str(r), mcus);
		else hal_log("%s: %s", v->name, path);
	}
	v->shown_ms = hal_millis();
}

int viewer_init(viewer_t *v)
{
	static const char *const ext[] = { "jpg", "jpeg", NULL };
	v->n = app_list(v->dir, ext, v->names, HAL_MAX_FILES);
	if (v->n == 0) { hal_log("%s: no %s in %s", v->name, v->what, v->dir); return -1; }
	v->idx = 0; v->dir_step = 1;
	show(v);
	return 0;
}

int viewer_process(viewer_t *v, act_t act, uint32_t now)
{
	if (act == ACT_RETURN) return 1;
	if (act == ACT_TURN_RIGHT || act == ACT_TURN_LEFT) {
		int step = act == ACT_TURN_RIGHT ? 1 : -1;
		if (v->keep_dir) v->dir_step = step;
		v->idx = (v->idx + step + v->n) % v->n;
		show(v);
	} else if (v->interval > 0 && (int32_t)(now - v->shown_ms) >= (int32_t)v->interval) {
		v->idx = (v->idx + v->dir_step + v->n) % v->n;
		show(v);
	}
	return 0;
}

void viewer_exit(viewer_t *v) { v->n = 0; }
