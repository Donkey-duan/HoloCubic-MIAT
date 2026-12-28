/* pixhash.h - FNV-1a hash of the pixel stream sent to the LCD (x, y, w, h, pixels).
 * Used to compare the PC simulation and the ESP32-S3 run without a frame buffer. */
#ifndef PIXHASH_H
#define PIXHASH_H
#include <stdint.h>
static inline uint32_t pixhash_block(uint32_t h, int x, int y, int w, int hh, const uint16_t *px)
{
	int i, n = w * hh;
	uint32_t hdr[4];
	hdr[0] = (uint32_t)x; hdr[1] = (uint32_t)y; hdr[2] = (uint32_t)w; hdr[3] = (uint32_t)hh;
	for (i = 0; i < 4; i++) { h = (h ^ (hdr[i] & 0xFFFFu)) * 16777619u; }
	for (i = 0; i < n; i++) { h = (h ^ px[i]) * 16777619u; }
	return h;
}
#define PIXHASH_INIT 2166136261u
#endif
