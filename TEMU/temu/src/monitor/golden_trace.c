#include "golden_trace.h"

#include <stdio.h>
#include <stdlib.h>

#define GOLDEN_TRACE_FILE "goldentrace.txt"

static FILE *golden_trace_fp = NULL;
static bool close_registered = false;

void golden_trace_close(void) {
	if (golden_trace_fp != NULL) {
		fflush(golden_trace_fp);
		fclose(golden_trace_fp);
		golden_trace_fp = NULL;
	}
}

void golden_trace_init(void) {
	if (golden_trace_fp != NULL) {
		return;
	}

	/* Binary mode keeps the trace's LF line endings identical on Windows
	 * and Linux, which matters when traces are compared byte-for-byte. */
	golden_trace_fp = fopen(GOLDEN_TRACE_FILE, "wb");
	if (golden_trace_fp == NULL) {
		fprintf(stderr, "Can not open '%s' for Golden Trace.\n", GOLDEN_TRACE_FILE);
		return;
	}

	/* Keep completed lines in the file even if the simulator exits abnormally. */
	setvbuf(golden_trace_fp, NULL, _IOLBF, 0);

	if (!close_registered) {
		atexit(golden_trace_close);
		close_registered = true;
	}
}

/*
 * LoongArch32_Lite instruction groups used by this experiment:
 *
 *   top-six-bits 0x00 : 3R / 2R / 2RI12 ALU and shift instructions (write rd)
 *   top-six-bits 0x05 : lu12i.w  (write rd)
 *   top-six-bits 0x07 : pcaddu12i (write rd)
 *   top-six-bits 0x0a : ld.b/ld.h/ld.w/ld.d write rd; st.b/st.h/st.w/st.d do not
 *   top-six-bits 0x10..0x1b : branches and jumps (excluded)
 *   top-six-bits 0x20 : TEMU trap 0x80000000 (no GPR write)
 *
 * All 17 instructions required by Level 2 that are not branches/stores fall
 * into the first three groups or the load group. Every such instruction puts
 * its destination in rd = instruction[4:0]. This is why the decoder can cover
 * sll.w/srl.w/sra.w/srai.w and slt/sltu/slti/sltui without duplicating the
 * complete CPU decode table.
 */
static uint32_t top_opcode(uint32_t instr) {
	return (instr >> 26) & 0x3f;
}

static uint32_t load_store_subop(uint32_t instr) {
	/* 2RI12 load/store instructions use bits [25:22] as a second opcode. */
	return (instr >> 22) & 0x0f;
}

bool golden_trace_decode_dest(uint32_t instr, int *rd) {
	uint32_t opcode = top_opcode(instr);

	if (rd == NULL) {
		return false;
	}

	/*
	 * The arithmetic/shift family, lu12i.w and pcaddu12i all write rd.
	 * For the Level 2 subset there is no non-writing instruction in the
	 * 0x00 group; the custom trap is in the 0x20 group.
	 */
	if (opcode == 0x00 || opcode == 0x05 || opcode == 0x07) {
		*rd = (int)(instr & 0x1f);
		return true;
	}

	/* 0x0a is load/store; 0x00..0x03 are the load sub-opcodes. */
	if (opcode == 0x0a && load_store_subop(instr) <= 0x03) {
		*rd = (int)(instr & 0x1f);
		return true;
	}

	return false;
}

bool golden_trace_is_excluded(uint32_t instr) {
	uint32_t opcode = top_opcode(instr);

	/* Branches, jumps and the register-link branch forms. */
	if (opcode >= 0x10 && opcode <= 0x1b) {
		return true;
	}

	/* The custom TEMU trap instruction. */
	if (opcode == 0x20) {
		return true;
	}

	/* Stores in the 0x0a load/store family. */
	if (opcode == 0x0a && load_store_subop(instr) >= 0x04) {
		return true;
	}

	return false;
}

void golden_trace_record(uint32_t pc, uint32_t instr, const uint32_t gpr[32]) {
	int rd;

	if (golden_trace_fp == NULL || gpr == NULL) {
		return;
	}

	if (!golden_trace_decode_dest(instr, &rd)) {
		return;
	}

	/* r0 is hard-wired to zero; no architectural write is committed. */
	if (rd == 0) {
		return;
	}

	fprintf(golden_trace_fp, "%08x\t\t\t%02d\t\t\t%08x\n",
			(unsigned)pc, rd, (unsigned)gpr[rd]);
}
