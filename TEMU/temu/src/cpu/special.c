#include "helper.h"
#include "monitor.h"

extern uint32_t instr;
extern char assembly[80];

/* invalid opcode */
make_helper(inv) {

	uint32_t temp;
	temp = instr_fetch(pc, 4);

	uint8_t *p = (void *)&temp;
	printf("invalid opcode(pc = 0x%08x): %02x %02x %02x %02x ...\n\n", 
			pc, p[3], p[2], p[1], p[0]);

	printf("There are two cases which will trigger this unexpected exception:\n\
1. The instruction at pc = 0x%08x is not implemented.\n\
2. Something is implemented incorrectly.\n", pc);
	printf("Find this pc value(0x%08x) in the disassembling result to distinguish which case it is.\n\n", pc);

	assert(0);
}

/* stop temu */
make_helper(temu_trap) {

	printf("\33[1;31mtemu: HIT GOOD TRAP\33[0m at $pc = 0x%08x\n\n", cpu.pc);

	temu_state = END;

}

/* 2RI16 branch: rj = instr[9:5], rd = instr[4:0], offset = signext(si16) << 2 */
static int32_t decode_branch_offset(uint32_t instr) {
	uint32_t imm16 = (instr >> 10) & 0xFFFF;
	int32_t simm16 = (int32_t)(imm16 & 0x7FFF) - (int32_t)(imm16 & 0x8000);
	return simm16 << 2;
}

static void take_branch(uint32_t instr) {
	uint32_t target = cpu.pc + (uint32_t)decode_branch_offset(instr);
	/* cpu_exec adds 4 after exec(), so pre-compensate here. */
	cpu.pc = target - 4U;
}

make_helper(beq) {

	int rj = (instr >> 5) & 0x1F;
	int rd = instr & 0x1F;
	uint32_t a = reg_w(rj);
	uint32_t b = reg_w(rd);

	if (a == b) {
		take_branch(instr);
	}
	sprintf(assembly, "beq\t%s,\t%s,\t%d", REG_NAME(rj), REG_NAME(rd), decode_branch_offset(instr) / 4);
}

make_helper(bne) {

	int rj = (instr >> 5) & 0x1F;
	int rd = instr & 0x1F;
	uint32_t a = reg_w(rj);
	uint32_t b = reg_w(rd);

	if (a != b) {
		take_branch(instr);
	}
	sprintf(assembly, "bne\t%s,\t%s,\t%d", REG_NAME(rj), REG_NAME(rd), decode_branch_offset(instr) / 4);
}

make_helper(blt) {

	int rj = (instr >> 5) & 0x1F;
	int rd = instr & 0x1F;
	int32_t a = (int32_t)reg_w(rj);
	int32_t b = (int32_t)reg_w(rd);

	if (a < b) {
		take_branch(instr);
	}
	sprintf(assembly, "blt\t%s,\t%s,\t%d", REG_NAME(rj), REG_NAME(rd), decode_branch_offset(instr) / 4);
}
