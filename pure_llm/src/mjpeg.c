/* mjpeg.c - see mjpeg.h */
#include <string.h>
#include "../platform/hal.h"
#include "mjpeg.h"

enum { S_SOI0, S_SOI1, S_MK0, S_MK1, S_LEN0, S_LEN1, S_SEG, S_ENT, S_ENTFF };

int mjpeg_open(mjpeg_t *m, const char *path)
{
	memset(m, 0, offsetof(mjpeg_t, frame));
	m->fh = hal_file_open(path);
	return m->fh < 0 ? -1 : 0;
}

void mjpeg_close(mjpeg_t *m)
{
	if (m->fh >= 0) hal_file_close(m->fh);
	m->fh = -1;
}

static void put(mjpeg_t *m, uint8_t b)
{
	if (m->len < MJPEG_FRAME_MAX) m->frame[m->len] = b;
	else m->oversize = 1;
	m->len++;
}

static void frame_begin(mjpeg_t *m)
{
	m->len = 0; m->oversize = 0; m->in_sos = 0;
	put(m, 0xFF); put(m, 0xD8);
	m->state = S_MK0;
}

/* end of a frame: deliver it or report it skipped */
static int frame_end(mjpeg_t *m, const uint8_t **p, uint32_t *len)
{
	m->state = S_SOI0;
	if (m->oversize) { m->skipped++; return MJ_SKIP; }
	m->frames++;
	*p = m->frame; *len = m->len;
	return MJ_FRAME;
}

int mjpeg_next(mjpeg_t *m, const uint8_t **p, uint32_t *len)
{
	uint32_t budget = MJPEG_BUDGET;
	if (m->fh < 0) return MJ_END;
	if (m->restart) { m->restart = 0; frame_begin(m); }
	while (budget--) {
		uint8_t b;
		if (m->cpos >= m->clen) {
			if (m->eof) break;
			m->clen = hal_file_read(m->fh, m->chunk, (int)sizeof m->chunk);
			m->cpos = 0;
			if (m->clen <= 0) { m->clen = 0; m->eof = 1; break; }
		}
		b = m->chunk[m->cpos++];
		switch (m->state) {
		case S_SOI0: if (b == 0xFF) m->state = S_SOI1; break;
		case S_SOI1:
			if (b == 0xD8) frame_begin(m);
			else if (b != 0xFF) m->state = S_SOI0;
			break;
		case S_MK0:                                   /* a marker must follow */
			if (b == 0xFF) { put(m, b); m->state = S_MK1; }
			else m->state = S_SOI0;                   /* broken header: drop, resync */
			break;
		case S_MK1:
			if (b == 0xFF) { put(m, b); break; }      /* fill byte */
			if (b == 0xD8) { frame_begin(m); break; } /* new image, header was cut */
			put(m, b);
			if (b == 0xD9) return frame_end(m, p, len);
			if ((b >= 0xD0 && b <= 0xD7) || b == 0x01) { m->state = S_MK0; break; }
			m->in_sos = (b == 0xDA);
			m->state = S_LEN0;
			break;
		case S_LEN0: put(m, b); m->seglen = b << 8; m->state = S_LEN1; break;
		case S_LEN1:
			put(m, b);
			m->seglen = (m->seglen | b) - 2;
			if (m->seglen < 0) m->state = S_SOI0;     /* impossible length: drop */
			else if (m->seglen == 0) m->state = m->in_sos ? S_ENT : S_MK0;
			else m->state = S_SEG;
			break;
		case S_SEG:
			put(m, b);
			if (--m->seglen == 0) m->state = m->in_sos ? S_ENT : S_MK0;
			break;
		case S_ENT:
			put(m, b);
			if (b == 0xFF) m->state = S_ENTFF;
			break;
		case S_ENTFF:
			if (b == 0xD8) {                          /* next image starts: this one was cut */
				m->restart = 1;
				m->len--;                             /* drop the 0xFF already stored */
				return frame_end(m, p, len);
			}
			put(m, b);
			if (b == 0xD9) return frame_end(m, p, len);
			if (b == 0x00 || (b >= 0xD0 && b <= 0xD7)) m->state = S_ENT;
			else if (b != 0xFF) { m->in_sos = (b == 0xDA); m->state = S_LEN0; }
			break;
		}
	}
	if (m->eof) {
		/* end of file: a frame in its scan without EOI is still worth decoding */
		if (m->state == S_ENT || m->state == S_ENTFF) {
			m->state = S_SOI0;
			return frame_end(m, p, len);
		}
		return MJ_END;
	}
	return MJ_AGAIN;
}
