/* trace.h - state-register trace for MIAT step 6 (controller verification).
 * After every scan all state registers are compared with the previous scan;
 * changes are written as "x10:1>0 x11:0>1". A FNV-1a hash over the register
 * vector of every scan gives one number that must be identical on the PC and
 * on the ESP32-S3 when both run the same scenario with the same virtual clock. */
#ifndef TRACE_H
#define TRACE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef void (*trace_emit_fn)(const char *line);
void trace_init(trace_emit_fn emit, trace_emit_fn csv, uint32_t csv_scans);
void trace_scan(uint32_t scan, uint32_t t_ms);
uint32_t trace_hash(void);
uint32_t trace_transitions(void);
#ifdef __cplusplus
}
#endif
#endif
