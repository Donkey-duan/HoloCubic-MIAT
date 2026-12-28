/* leakbench.c - R-d on the board: the original's file list (sd_card.cpp listDir / release_file_info,
 * transcribed as in tests/test_filelist.c) run against this board's own heap, one call pair per
 * visit to the film folder, until the original would fail.  The original's video_start
 * (mjpeg_decoder.cpp:146) then mallocs a 20,000 B movie buffer and never checks the result, so
 * the visit at which the largest free block drops under 20,000 B is where it would dereference
 * NULL.  The second half runs this project's listing (fixed tables, nothing kept on the heap) for
 * the same number of visits and more. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "../hal/hal.h"

#define MOVIE_BUFFER_SIZE 20000            /* upstream mjpeg_decoder.cpp:15 */

enum FILE_TYPE { FILE_TYPE_FILE, FILE_TYPE_FOLDER };
typedef struct File_Info {
	char *file_name;
	enum FILE_TYPE file_type;
	struct File_Info *front_node;
	struct File_Info *next_node;
} File_Info;

/* The original board (ESP32-PICO-D4) has no PSRAM, so every allocation of the transcription is
 * held to internal RAM, and internal RAM is what is measured.  This K10 has 8 MB of PSRAM; left
 * to the default allocator the loss would be spread over it and the failure point would say
 * nothing about the original's board. */
#define M(n) heap_caps_malloc((n), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
#define HEAP_FREE() heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
#define HEAP_BLOCK() heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)

/* transcription; the only addition is a NULL check so the bench can stop instead of faulting */
static File_Info *listDir(const char *dirname, const char *const *names, int count, int *oom)
{
	int dir_len = (int)strlen(dirname) + 1, i;
	File_Info *head_file = (File_Info *)M(sizeof(File_Info));
	if (!head_file) { *oom = 1; return NULL; }
	head_file->file_type = FILE_TYPE_FOLDER;
	head_file->file_name = (char *)M((size_t)dir_len);
	if (!head_file->file_name) { *oom = 1; return NULL; }
	strncpy(head_file->file_name, dirname, (size_t)dir_len - 1);
	head_file->file_name[dir_len - 1] = 0;
	head_file->front_node = NULL;
	head_file->next_node = NULL;
	File_Info *file_node = head_file;
	for (i = 0; i < count; i++) {
		const char *fn = names[i];
		int filename_len = (int)strlen(fn);
		file_node->next_node = (File_Info *)M(sizeof(File_Info));
		if (!file_node->next_node) { *oom = 1; return NULL; }
		file_node->next_node->front_node = file_node;
		file_node = file_node->next_node;
		file_node->file_name = (char *)M((size_t)filename_len);
		if (!file_node->file_name) { *oom = 1; return NULL; }
		strncpy(file_node->file_name, fn, (size_t)filename_len);
		file_node->file_name[filename_len] = 0;
		file_node->next_node = NULL;
		file_node->file_type = FILE_TYPE_FILE;
	}
	if (NULL != head_file->next_node) {
		file_node->next_node = head_file->next_node;
		head_file->next_node->front_node = file_node;
	}
	return head_file;
}

static void release_file_info(File_Info *info)
{
	File_Info *cur_node = NULL;
	if (NULL == info) return;
	for (cur_node = info->next_node; NULL != cur_node;) {
		if (info->next_node == cur_node) break;
		File_Info *tmp = cur_node;
		cur_node = cur_node->next_node;
		free(tmp);
	}
	free(info);
}

static char s_names[253][32];
static const char *s_ptr[253];
static char s_ours[64][HAL_NAME_LEN];

static const char *s_album[] = { "photo1.jpg", "photo2.jpg", "photo3.jpg",
                                  "photo4.jpg", "photo5.jpg", "photo6.jpg" };

#ifndef LEAK_CASE
#define LEAK_CASE 253           /* 253: the film folder of R-f; 6: an album of six photos */
#endif

/* One case per boot, so nothing has to be handed back and the bench adds nothing to the heap it
 * measures.  It stops at the first visit after which the original's 20,000 B movie buffer can no
 * longer be allocated - the point where video_start would dereference NULL - instead of driving
 * the board into a full exhaustion that would also take the logger down. */
void leak_bench(void)
{
	int i, v, oom = 0, fail_at = 0, n = LEAK_CASE == 6 ? 6 : 253, every = LEAK_CASE == 6 ? 100 : 1;
	const char *const *names = LEAK_CASE == 6 ? s_album : s_ptr;
	size_t f0, b0, f, b;

	for (i = 0; i < 253; i++) {
		snprintf(s_names[i], sizeof s_names[i], "clip_%03d_240x240_20fps.mjpeg", i);
		s_ptr[i] = s_names[i];
	}
	/* ours: list into fixed tables, as the datapath does on entering an app */
	f0 = HEAP_FREE();
	for (v = 0; v < 10000; v++) hal_storage_list("/movie", s_ours, 64);
	f = HEAP_FREE();
	hal_log("[LEAK] ours: 10000 visits, internal free %u -> %u B (change %d B)",
	        (unsigned)f0, (unsigned)f, (int)f - (int)f0);

	f0 = HEAP_FREE(); b0 = HEAP_BLOCK();
	hal_log("[LEAK] original, %d files: start internal free %u B, largest block %u B", n, (unsigned)f0, (unsigned)b0);
	f = f0; b = b0;
	for (v = 1; v <= 5000; v++) {
		File_Info *h = listDir("/movie", names, n, &oom);
		if (oom) break;
		release_file_info(h);
		f = HEAP_FREE(); b = HEAP_BLOCK();
		if (v % every == 0 || b < MOVIE_BUFFER_SIZE)
			hal_log("[LEAK] original, %d files, visit %d: free %u B, largest block %u B", n, v, (unsigned)f, (unsigned)b);
		if (b < MOVIE_BUFFER_SIZE) { fail_at = v; break; }
	}
	hal_log("[LEAK] original, %d files: %u B lost per visit; the 20,000 B movie buffer no longer fits after visit %d%s",
	        n, (unsigned)((f0 - f) / (unsigned)(v > 1 ? v : 1)), fail_at, oom ? " (listDir itself ran out first)" : "");
	hal_log("[LEAK] done");
}
