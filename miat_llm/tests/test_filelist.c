/* test_filelist.c - R-d: the original's file list, transcribed from
 *   upstream/HoloCubic_AIO/AIO_Firmware_PIO/src/driver/sd_card.cpp  (listDir :183, release_file_info :18)
 * with the SD iteration replaced by an array of names.  Every allocation goes through a counting
 * allocator that keeps a guard byte after each block, so the test can say how many bytes one
 * enter/exit of the album or the video app leaves behind and how many writes land past the end.
 * The album (picture.cpp:119/212) and the video app (media_player.cpp:159/280) both list their
 * folder on entry and release it on exit.
 * usage: build/test_filelist.exe   -> last line "failed=0" */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------- counting allocator with a guard byte after every block */
#define MAXB 200000
static struct { unsigned char *p; size_t n; } s_live[MAXB];
static int s_nlive;
static size_t s_bytes;
#define GUARD 0xA5

#ifdef PLAIN_ALLOC
/* for an AddressSanitizer run: no guard byte, so the overrun lands outside the block */
#define M(n) malloc(n)
#define F(p) free(p)
static int overflows(void) { return 0; }
static void reset_all(void) {}
#else
static void *M(size_t n)
{
	unsigned char *p = malloc(n + 1);
	if (!p || s_nlive >= MAXB) { printf("FAIL out of test memory\n"); exit(2); }
	p[n] = GUARD;
	s_live[s_nlive].p = p; s_live[s_nlive].n = n; s_nlive++;
	s_bytes += n;
	return p;
}
static void F(void *v)
{
	int i;
	if (!v) return;
	for (i = 0; i < s_nlive; i++)
		if (s_live[i].p == v) {
			s_bytes -= s_live[i].n;
			s_live[i] = s_live[--s_nlive];
			free(v);
			return;
		}
	printf("FAIL free of a block the allocator never gave\n");
	exit(2);
}
static int overflows(void)            /* live blocks whose guard byte was overwritten */
{
	int i, n = 0;
	for (i = 0; i < s_nlive; i++) if (s_live[i].p[s_live[i].n] != GUARD) n++;
	return n;
}
static void reset_all(void) { while (s_nlive) F(s_live[0].p); }
#endif

/* ---------------- transcription of the upstream code (types and names kept) */
enum FILE_TYPE { FILE_TYPE_FILE, FILE_TYPE_FOLDER };
struct File_Info {
	char *file_name;
	enum FILE_TYPE file_type;
	struct File_Info *front_node;
	struct File_Info *next_node;
};
typedef struct File_Info File_Info;

static File_Info *listDir(const char *dirname, const char *const *names, int count)
{
	int dir_len = (int)strlen(dirname) + 1, i;
	File_Info *head_file = (File_Info *)M(sizeof(File_Info));
	head_file->file_type = FILE_TYPE_FOLDER;
	head_file->file_name = (char *)M((size_t)dir_len);
	strncpy(head_file->file_name, dirname, (size_t)dir_len - 1);
	head_file->file_name[dir_len - 1] = 0;
	head_file->front_node = NULL;
	head_file->next_node = NULL;
	File_Info *file_node = head_file;
	for (i = 0; i < count; i++) {
		const char *fn = names[i];
		int filename_len = (int)strlen(fn);
		file_node->next_node = (File_Info *)M(sizeof(File_Info));
		file_node->next_node->front_node = file_node;
		file_node = file_node->next_node;
		file_node->file_name = (char *)M((size_t)filename_len);
		strncpy(file_node->file_name, fn, (size_t)filename_len);
		file_node->file_name[filename_len] = 0;          /* sd_card.cpp: one past the block */
		file_node->next_node = NULL;
		file_node->file_type = FILE_TYPE_FILE;
	}
	if (NULL != head_file->next_node) {
		file_node->next_node = head_file->next_node;     /* the data nodes become a ring */
		head_file->next_node->front_node = file_node;
	}
	return head_file;
}

static void release_file_info(File_Info *info)
{
	File_Info *cur_node = NULL;
	if (NULL == info) return;
	for (cur_node = info->next_node; NULL != cur_node;) {
		if (info->next_node == cur_node) break;          /* true on the first pass */
		File_Info *tmp = cur_node;
		cur_node = cur_node->next_node;
		F(tmp);
	}
	F(info);
}

#ifndef PLAIN_ALLOC
/* what the release has to do: walk the ring once, free every name and node, then the head */
static void release_fixed(File_Info *info)
{
	File_Info *first, *cur;
	if (!info) return;
	first = cur = info->next_node;
	while (cur) {
		File_Info *nx = cur->next_node;
		F(cur->file_name);
		F(cur);
		cur = (nx == first) ? NULL : nx;
	}
	F(info->file_name);
	F(info);
}
#endif

static int fails;
static void check(const char *name, int ok, const char *info)
{
	printf("%s %s  %s\n", ok ? "PASS" : "FAIL", name, info);
	fails += !ok;
}

int main(void)
{
	static const char *album[] = { "photo1.jpg", "photo2.jpg", "photo3.jpg",
	                               "photo4.jpg", "photo5.jpg", "photo6.jpg" };
	static char big_names[253][32];
	static const char *big[253];
	char info[200];
	size_t per;
	int i, nb, ov;

	for (i = 0; i < 253; i++) {          /* R-f: a user's film folder held 253 files */
		snprintf(big_names[i], sizeof big_names[i], "clip_%03d_240x240_20fps.mjpeg", i);
		big[i] = big_names[i];
	}

	/* one enter/exit of the album with six photos */
	release_file_info(listDir("/image", album, 6));
	per = s_bytes; nb = s_nlive; ov = overflows();
	snprintf(info, sizeof info, "%zu B in %d blocks stay allocated after one enter and exit", per, nb);
	check("album, 6 photos: the list is not released", nb == 6 * 2 + 1, info);
	snprintf(info, sizeof info, "%d of 6 file names were written one byte past their block", ov);
	check("album, 6 photos: every name overruns its block", ov == 6, info);

	/* the leak repeats on every visit */
	for (i = 1; i < 100; i++) release_file_info(listDir("/image", album, 6));
	snprintf(info, sizeof info, "%zu B after 100 visits (%zu B per visit)", s_bytes, s_bytes / 100);
	check("album: the loss grows linearly with visits", s_bytes == per * 100, info);
	reset_all();

	/* the 253-file film folder of R-f */
	release_file_info(listDir("/movie", big, 253));
	snprintf(info, sizeof info, "%zu B in %d blocks per enter and exit", s_bytes, s_nlive);
	check("film folder, 253 files: the whole list is lost on every visit", s_nlive == 253 * 2 + 1, info);
	reset_all();

#ifndef PLAIN_ALLOC
	/* the same 253-file listing, released correctly, a thousand times */
	for (i = 0; i < 1000; i++) release_fixed(listDir("/movie", big, 253));
	snprintf(info, sizeof info, "%zu B in %d blocks left after 1000 visits", s_bytes, s_nlive);
	check("a correct release leaves nothing", s_nlive == 0 && s_bytes == 0, info);
#endif
	printf("failed=%d\n", fails);
	return fails != 0;
}
