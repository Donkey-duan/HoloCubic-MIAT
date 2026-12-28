/* mjpeg.h - frame extractor for .mjpeg files (concatenated JPEG images, SOI..EOI).
 *
 * The original firmware searched the byte pair FF D9 in a 20000-byte buffer and read forever
 * when a file ended without EOI. This extractor follows the JPEG syntax instead (segment
 * lengths, byte stuffing in the scan) and never blocks:
 *   - frames larger than MJPEG_FRAME_MAX are skipped (MJ_SKIP), the stream stays in sync,
 *   - garbage between frames is ignored, a frame cut by a new SOI is delivered as it is,
 *   - a last frame without EOI is delivered at end of file, then MJ_END,
 *   - at most MJPEG_BUDGET bytes are scanned per call (MJ_AGAIN: call again later).
 */
#ifndef MJPEG_H
#define MJPEG_H
#include <stdint.h>

#define MJPEG_FRAME_MAX 16384
#define MJPEG_BUDGET    65536

enum { MJ_FRAME = 1, MJ_END = 0, MJ_SKIP = -1, MJ_AGAIN = -2 };

typedef struct {
	int      fh;
	uint8_t  chunk[1024];
	int      clen, cpos, eof;
	int      state, seglen, in_sos, oversize, restart;
	uint32_t len;
	uint32_t frames, skipped;
	uint8_t  frame[MJPEG_FRAME_MAX];
} mjpeg_t;

int  mjpeg_open(mjpeg_t *m, const char *path);       /* 0 ok, <0 cannot open */
/* MJ_FRAME: *p / *len = one JPEG (valid until the next call); MJ_END; MJ_SKIP; MJ_AGAIN */
int  mjpeg_next(mjpeg_t *m, const uint8_t **p, uint32_t *len);
void mjpeg_close(mjpeg_t *m);

#endif
