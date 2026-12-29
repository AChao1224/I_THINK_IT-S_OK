#ifndef __GOLDEN_TRACE_H__
#define __GOLDEN_TRACE_H__

#include "common.h"

/*
 * Golden Trace output for the LoongArch32_Lite (Level 2) subset.
 *
 * The trace is the human-readable text file "goldentrace.txt" in the
 * current working directory. Each line has three tab-separated fields:
 *
 *   pc(8 hex digits)    rd(2 decimal digits)    value(8 hex digits)
 *
 * Only instructions that write a general-purpose register are recorded.
 * Branches/jumps and stores are intentionally excluded, as required by
 * the course PPT. Writes to $r0 are not architectural and are omitted.
 *
 * The destination register is decoded from the instruction encoding, so
 * a write is recorded even when the new value equals the old value.
 */

void golden_trace_init(void);
void golden_trace_close(void);

/*
 * Record one retired instruction.
 *
 * pc       : architectural PC of the instruction (normally 0x80000000+)
 * instr    : 32-bit instruction word
 * gpr      : GPR values after the instruction has completed
 */
void golden_trace_record(uint32_t pc, uint32_t instr, const uint32_t gpr[32]);

/*
 * Helpers used by tests and by CPU authors when extending the instruction
 * set. golden_trace_decode_dest() returns true only for a GPR-writing,
 * non-branch, non-store instruction, and writes the destination index to
 * *rd. It does not filter $r0; golden_trace_record() does that.
 */
bool golden_trace_decode_dest(uint32_t instr, int *rd);
bool golden_trace_is_excluded(uint32_t instr);

#endif
