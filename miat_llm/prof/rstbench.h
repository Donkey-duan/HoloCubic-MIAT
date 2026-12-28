/* rstbench.h - data-parallel JPEG decode: one frame split at its restart intervals.
 * The entropy stage is serial only inside a restart interval, so a stream encoded with one
 * restart per MCU row can be decoded by both cores at once, each taking half the segments.
 * Correctness is proven on the PC by tests/test_rstsplit.c (pixel for pixel); here the two
 * halves are compared with the sequential decode by an order-independent checksum, because
 * the MCUs no longer arrive in raster order. */
#ifndef RSTBENCH_H
#define RSTBENCH_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
	uint32_t frames, segs, mismatch;
	uint64_t cyc_1core, cyc_2core;   /* whole frames */
	uint64_t busy_a, busy_b;         /* each worker's own cycles in the split run */
	uint64_t prep;                   /* of which: jd_prepare, paid once per worker per frame */
} RstResult;
int rst_bench(const uint8_t *mjpeg, size_t len, RstResult *r);
#ifdef __cplusplus
}
#endif
#endif
