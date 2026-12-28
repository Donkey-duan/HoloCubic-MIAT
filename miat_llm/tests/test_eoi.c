/* test_eoi.c - P4 (report §5): the two defects of the original's MJPEG framing, replayed on real
 * data.  The function under test is a transcription of the upstream
 *   upstream/HoloCubic_AIO/AIO_Firmware_PIO/src/app/media_player/mjpeg_decoder.cpp:67
 * readJpegFromFile(), with its own constants, reading through a callback instead of File so it
 * can run on the PC.  Nothing of ours is used here: the point is that the defects are the
 * original's, not ones we introduced.
 * usage: build/test_eoi.exe data/sd_eoi/movie/<clip> data/sd/movie/<clip>  -> "failed=0" */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EACH_READ_SIZE 2500     /* upstream mjpeg_decoder.cpp:13 */
#define JPEG_BUFFER_SIZE 10000  /* upstream :14  (m_jpegBuf)     */
#define MOVIE_BUFFER_SIZE 20000 /* upstream :15  (m_displayBuf)  */

static int fails;
static void check(const char *name, int ok, const char *info)
{
	printf("%s %s%s%s\n", ok ? "PASS" : "FAIL", name, ok ? "" : "  ", ok ? "" : (info ? info : ""));
	fails += !ok;
}

static uint8_t m_displayBuf[MOVIE_BUFFER_SIZE];
static uint8_t m_jpegBuf[JPEG_BUFFER_SIZE];
static int32_t m_bufSaveTail;

/* the loop of the original, with one addition: a cap on how many times it may read, so that the
 * test terminates.  reads_at_eof counts the reads that returned 0 - the original keeps going. */
static long g_reads_at_eof;
static uint32_t orig_readJpegFromFile(FILE *f, long cap)
{
	int32_t read_size = 0;
	int32_t pos = 0;
	int isFound = 0;
	long loops = 0;
	g_reads_at_eof = 0;
	while (1) {
		if (++loops > cap) return 0xFFFFFFFFu;          /* did not return: the hang */
		for (; pos < m_bufSaveTail - 1; ++pos)
			if (m_displayBuf[pos] == 0xFF && m_displayBuf[pos + 1] == 0xD9) { isFound = 1; break; }
		if (isFound) break;
		if (m_bufSaveTail + EACH_READ_SIZE > MOVIE_BUFFER_SIZE) { m_bufSaveTail = 0; pos = 0; }
		read_size = (int32_t)fread(&m_displayBuf[m_bufSaveTail], 1, EACH_READ_SIZE, f);
		if (read_size == 0) g_reads_at_eof++;           /* the original never looks at this */
		m_bufSaveTail += read_size;
	}
	if (pos + 2 < JPEG_BUFFER_SIZE)
		memcpy(m_jpegBuf, m_displayBuf, (size_t)pos + 2);
	memmove(m_displayBuf, &m_displayBuf[pos + 2], (size_t)(m_bufSaveTail - pos - 2));
	m_bufSaveTail = m_bufSaveTail - pos - 2;
	return (uint32_t)(pos + 2);
}

/* the one line we added: stop when the file is over (core/datapath.c, A43) */
static uint32_t fixed_readJpegFromFile(FILE *f, long cap, int *eof)
{
	int32_t read_size = 0, pos = 0;
	int isFound = 0;
	long loops = 0;
	*eof = 0;
	while (1) {
		if (++loops > cap) return 0xFFFFFFFFu;
		for (; pos < m_bufSaveTail - 1; ++pos)
			if (m_displayBuf[pos] == 0xFF && m_displayBuf[pos + 1] == 0xD9) { isFound = 1; break; }
		if (isFound) break;
		if (m_bufSaveTail + EACH_READ_SIZE > MOVIE_BUFFER_SIZE) { m_bufSaveTail = 0; pos = 0; }
		read_size = (int32_t)fread(&m_displayBuf[m_bufSaveTail], 1, EACH_READ_SIZE, f);
		if (read_size <= 0) { *eof = 1; return 0; }     /* <- the fix: hand the film back to A42 */
		m_bufSaveTail += read_size;
	}
	if (pos + 2 < JPEG_BUFFER_SIZE) memcpy(m_jpegBuf, m_displayBuf, (size_t)pos + 2);
	memmove(m_displayBuf, &m_displayBuf[pos + 2], (size_t)(m_bufSaveTail - pos - 2));
	m_bufSaveTail = m_bufSaveTail - pos - 2;
	return (uint32_t)(pos + 2);
}

static FILE *must_open(const char *p)
{
	FILE *f = fopen(p, "rb");
	if (!f) { printf("FAIL cannot open %s\n", p); exit(2); }
	return f;
}

/* whole frames in a file = end markers in it (the cut frame has none) */
static int count_whole(const char *path)
{
	FILE *f = must_open(path);
	int c, prev = 0, k = 0;
	while ((c = fgetc(f)) != EOF) { if (prev == 0xFF && c == 0xD9) k++; prev = c; }
	fclose(f);
	return k;
}

int main(int argc, char **argv)
{
	const char *cut = argc > 1 ? argv[1] : "data/sd_eoi/movie/butterfly_240x240_20fps.mjpeg";
	const char *whole = argc > 2 ? argv[2] : "data/sd/movie/butterfly_240x240_20fps.mjpeg";
	char info[160];
	FILE *f;
	uint32_t n;
	int eof, i, whole_n;

	/* 1. the transcription is faithful: on a sound film it returns frames */
	f = must_open(whole);
	m_bufSaveTail = 0;
	n = orig_readJpegFromFile(f, 1000);
	check("original: a sound film yields a frame", n > 0 && n < JPEG_BUFFER_SIZE, "");
	fclose(f);

	/* 2. the defect: the last frame has no FFD9, so read() returns 0 for ever */
	whole_n = count_whole(cut);
	f = must_open(cut);
	m_bufSaveTail = 0;
	for (i = 0; i < whole_n + 5; i++) {             /* the whole frames come out normally */
		n = orig_readJpegFromFile(f, 1000);
		if (n == 0xFFFFFFFFu) break;                /* the call after them does not return */
	}
	snprintf(info, sizeof info, "stopped after %d frames, n=%u", i, (unsigned)n);
	check("original: the unterminated tail never returns (hang)", n == 0xFFFFFFFFu, info);
	snprintf(info, sizeof info, "reads returning 0: %ld", g_reads_at_eof);
	check("original: it keeps reading a file that is over", g_reads_at_eof > 900, info);
	fclose(f);

	/* 3. the same film through the fixed loop: it reports the end instead */
	f = must_open(cut);
	m_bufSaveTail = 0;
	for (i = 0; i < whole_n + 5; i++) {
		n = fixed_readJpegFromFile(f, 1000, &eof);
		if (eof || n == 0xFFFFFFFFu) break;
	}
	snprintf(info, sizeof info, "frames=%d eof=%d n=%u", i, eof, (unsigned)n);
	check("fixed: the end of the film is reported, not spun on", eof == 1 && n == 0, info);
	check("fixed: the whole frames before it were still delivered", i == whole_n, info);
	fclose(f);

	/* 4. a frame of 12,000 B: the original skips the copy but returns the oversize length,
	 *    and the caller does TJpgDec.drawJpg(0, 0, m_jpegBuf, jpg_size) on a 10,000 B buffer */
	{
		const char *big = "build/test_eoi_big.mjpeg";
		FILE *w = fopen(big, "wb");
		if (!w) { printf("FAIL cannot write %s\n", big); return 2; }
		for (i = 0; i < 11998; i++) fputc(i == 0 ? 0xFF : (i == 1 ? 0xD8 : (i * 7) & 0x7F), w);
		fputc(0xFF, w); fputc(0xD9, w);
		fclose(w);
		f = must_open(big);
		m_bufSaveTail = 0;
		n = orig_readJpegFromFile(f, 1000);
		snprintf(info, sizeof info, "returned %u for a %d B buffer", (unsigned)n, JPEG_BUFFER_SIZE);
		printf("     (%s)\n", info);
		check("original: an oversize frame returns a length past the end of m_jpegBuf",
		      n > (uint32_t)JPEG_BUFFER_SIZE, info);
		fclose(f);
	}

	printf("failed=%d\n", fails);
	return fails != 0;
}
