/* trace.c - see trace.h */
#include <stdio.h>
#include <string.h>
#include "trace.h"
#include "miat_sys.h"

typedef struct { const char *name; int *reg; } RegRef;
static const RegRef k_regs[] = {
	{"x0",&x0},{"x1",&x1},{"x2",&x2},{"x3",&x3},{"x4",&x4},{"x5",&x5},{"x6",&x6},
	{"x10",&x10},{"x11",&x11},{"x12",&x12},{"x13",&x13},{"x14",&x14},{"x15",&x15},
	{"x20",&x20},{"x21",&x21},{"x22",&x22},{"x23",&x23},{"x24",&x24},
	{"x30",&x30},{"x31",&x31},{"x32",&x32},{"x33",&x33},{"x34",&x34},
	{"x40",&x40},{"x41",&x41},{"x42",&x42},{"x43",&x43},{"x44",&x44},{"x45",&x45},
	{"x50",&x50},{"x51",&x51},{"x52",&x52},{"x53",&x53},{"x54",&x54},{"x55",&x55},
	{"x56",&x56},{"x57",&x57},{"x58",&x58},
};
#define NREG ((int)(sizeof k_regs / sizeof k_regs[0]))
#define IDX_X51 30   /* position of x51 in k_regs */
#define IDX_X55 34   /* position of x55 in k_regs */

static int s_prev[NREG];
static trace_emit_fn s_emit, s_csv;
static uint32_t s_csv_scans, s_hash = 2166136261u, s_trans, s_suppressed;
static int s_mcu_seen, s_first = 1, s_quiet, s_sig_i;
#define SIGN 12
static uint32_t s_sig[SIGN];

void trace_init(trace_emit_fn emit, trace_emit_fn csv, uint32_t csv_scans)
{
	char line[1024];
	int i, n = 0;
	s_emit = emit; s_csv = csv; s_csv_scans = csv_scans;
	if (s_csv) {
		n += snprintf(line + n, sizeof line - n, "scan,t_ms");
		for (i = 0; i < NREG; i++) n += snprintf(line + n, sizeof line - n, ",%s", k_regs[i].name);
		s_csv(line);
	}
}

static int is_mcu_loop_reg(int i)
{
	const char *nm = k_regs[i].name;
	return !strcmp(nm, "x52") || !strcmp(nm, "x53") || !strcmp(nm, "x54") || !strcmp(nm, "x55");
}

void trace_scan(uint32_t scan, uint32_t t_ms)
{
	char line[1024];
	int i, n, changed = 0, only_loop = 1, cur, seen;
	uint32_t sig;
	for (i = 0; i < NREG; i++) {
		cur = *k_regs[i].reg;
		s_hash = (s_hash ^ (uint32_t)(cur & 1)) * 16777619u;
		if (cur != s_prev[i] || s_first) {
			changed++;
			if (!is_mcu_loop_reg(i)) only_loop = 0;
		}
	}
	if (s_csv && scan < s_csv_scans) {
		n = snprintf(line, sizeof line, "%u,%u", scan, t_ms);
		for (i = 0; i < NREG; i++) n += snprintf(line + n, sizeof line - n, ",%d", *k_regs[i].reg);
		s_csv(line);
	}
	if (!changed) return;
	if (x51 && !s_prev[IDX_X51]) s_mcu_seen = 0;               /* x51 rising: new image */
	if (x55 && !s_prev[IDX_X55]) s_mcu_seen++;                      /* x55 rising: one MCU done */
	for (i = 0; i < NREG; i++) if (*k_regs[i].reg != s_prev[i]) s_trans++;
	/* signature of this change set: a cycle that repeats an already printed
	   pattern (idle menu loop, MCU loop) is folded into one summary line */
	sig = 2166136261u;
	for (i = 0; i < NREG; i++)
		if (*k_regs[i].reg != s_prev[i]) sig = (sig ^ (uint32_t)(i * 2 + (*k_regs[i].reg & 1))) * 16777619u;
	for (i = 0, seen = 0; i < SIGN; i++) if (s_sig[i] == sig) seen = 1;
	s_sig[s_sig_i] = sig; s_sig_i = (s_sig_i + 1) % SIGN;
	if (!s_first && ((only_loop && s_mcu_seen > 2) || (seen && s_quiet >= 0 && ++s_quiet > 12))) {
		s_suppressed++;
	} else if (s_emit) {
		if (!seen) s_quiet = 0;
		if (s_suppressed) {
			snprintf(line, sizeof line, "              ... %u repetitive scans not shown (MCU loop / idle cycle)", s_suppressed);
			s_emit(line);
			s_suppressed = 0;
		}
		n = snprintf(line, sizeof line, "scan %7u t=%6u ms |", scan, t_ms);
		for (i = 0; i < NREG; i++) {
			cur = *k_regs[i].reg;
			if (cur != s_prev[i] && !s_first) n += snprintf(line + n, sizeof line - n, " %s:%d>%d", k_regs[i].name, s_prev[i], cur);
		}
		n += snprintf(line + n, sizeof line - n, " | active:");
		for (i = 0; i < NREG; i++) if (*k_regs[i].reg) n += snprintf(line + n, sizeof line - n, " %s", k_regs[i].name);
		s_emit(line);
	}
	for (i = 0; i < NREG; i++) s_prev[i] = *k_regs[i].reg;
	s_first = 0;
}

uint32_t trace_hash(void) { return s_hash; }
uint32_t trace_transitions(void) { return s_trans; }
