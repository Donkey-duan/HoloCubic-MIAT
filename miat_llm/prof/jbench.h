/* JPEG stage benchmark + bit-exact check (shared by PC and ESP32-S3 builds). */
#ifndef JBENCH_H
#define JBENCH_H
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

#define JB_MAX_W 240
#define JB_MAX_H 240

typedef struct {
	/* accumulated ticks of the stage decoder, per stage */
	uint64_t t_entropy, t_idct, t_color, t_output;
	uint64_t t_reference;           /* whole jd_decomp() for the same frames */
	uint32_t frames, mcus;
	uint32_t blk_idct, blk_dcfill, blk_other;
	uint32_t mismatches;            /* pixels that differ between reference and stage decoder */
	int last_error;                 /* JRESULT of the first failure, 0 if none */
} JBenchResult;

/* Find the next complete JPEG (SOI..EOI) in buf starting at *pos.
   Returns its length and sets *start; returns 0 when no more frames. */
size_t jb_next_frame(const uint8_t *buf, size_t len, size_t *pos, size_t *start);

/* Decode one frame with jd_decomp() (reference) and with the stage API,
   compare the two RGB565 frame buffers and accumulate timing.
   If gold_idct / gold_color are non-NULL, golden vectors are appended to them. */
int jb_frame(const uint8_t *jpg, size_t len, JBenchResult *r,
             FILE *gold_idct, FILE *gold_color, uint16_t *fb_out);

#endif
