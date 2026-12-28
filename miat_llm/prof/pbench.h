/* Dual-core pipeline benchmark for the JPEG decoder (shared by PC and ESP32-S3).
   Stage split follows the GRAFCET G5 AND-divergence:
     branch A (producer core): A52 entropy decode + A53 IDCT of MCU k+1
     branch B (consumer core): A54 colour conversion + A55 output of MCU k
   MCUs are handed over through a ring of PB_RING YCbCr slots.
   Every variant is checked against jd_decomp() with the same FNV-1a output hash
   that jbench uses, so a variant either reproduces TJpgDec bit for bit or fails. */
#ifndef PBENCH_H
#define PBENCH_H
#include <stdint.h>
#include <stddef.h>

enum { PV_REF, PV_SC_ORIG, PV_SC_FAST, PV_DC_ORIG, PV_DC_FAST, PV_DC_FAST_LOCK,
#ifdef HAVE_ESP_NEW_JPEG
       PV_ESPJPEG,          /* Espressif's SIMD decoder, as a competing baseline (not bit-exact) */
#endif
       PV_N };
/* PV_DC_FAST_LOCK: two cores but lock-step (branch A waits for B after every MCU), so the
   branches never run at the same time: busy times without inter-core interference */

typedef struct {
	uint64_t cyc[PV_N];         /* producer-core cycles per variant (whole frames) */
	uint64_t busy_a[PV_N];      /* producer busy cycles in A52+A53 (dual variants) */
	uint64_t busy_b[PV_N];      /* consumer busy cycles in A54+A55 (dual variants) */
	uint32_t hash_ok[PV_N];     /* frames whose output hash equals jd_decomp() */
	uint32_t frames, mcus, errors;
} PBenchResult;

extern const char *const pb_variant_name[PV_N];

void pb_init(void);             /* colour tables; on ESP32 also starts the consumer task */
int pb_frame(const uint8_t *jpg, size_t len, PBenchResult *r);   /* runs all variants on one frame */

#endif
