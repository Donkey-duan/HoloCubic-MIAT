/* Cycle counter abstraction: PC (x86 TSC) and ESP32-S3 (Xtensa CCOUNT). */
#ifndef CYC_H
#define CYC_H
#include <stdint.h>

#if defined(ESP_PLATFORM) && defined(__XTENSA__)
/* CCOUNT special register: one tick per CPU clock (works on IDF 4.4 and 5.x) */
static inline uint32_t cyc_now(void) { uint32_t c; __asm__ __volatile__("rsr %0, ccount" : "=a"(c)); return c; }
#elif defined(__x86_64__) || defined(__i386__)
#include <x86intrin.h>
static inline uint32_t cyc_now(void) { return (uint32_t)__rdtsc(); }
#else
#include <time.h>
static inline uint32_t cyc_now(void) { return (uint32_t)clock(); }
#endif

/* modulo-2^32 difference: valid while one interval < 2^32 ticks */
static inline uint32_t cyc_delta(uint32_t t0, uint32_t t1) { return t1 - t0; }

#endif
