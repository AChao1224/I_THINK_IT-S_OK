#include "helper.h"
#include "monitor.h"
#include "reg.h"

extern uint32_t instr;
extern char assembly[80];

/* decode 1RI20 instruction: rd = instr[4:0], si20 = instr[24:5] */
static void decode_i20_type(uint32_t instr) {

	op_src2->type = OP_TYPE_IMM;
	op_src2->imm = (instr >> 5) & 0x000FFFFF;
	op_src2->val = op_src2->imm;

	op_dest->type = OP_TYPE_REG;
	op_dest->reg = instr & 0x0000001F;
}

make_helper(lu12i_w) {

	decode_i20_type(instr);
	/* (si20 << 12) as a 32-bit value is already sign-extended at bit 31. */
	reg_write(op_dest->reg, op_src2->val << 12);
	sprintf(assembly, "lu12i.w\t%s,\t0x%05x", REG_NAME(op_dest->reg), op_src2->imm);
}

make_helper(pcaddu12i) {

	decode_i20_type(instr);
	reg_write(op_dest->reg, cpu.pc + (op_src2->val << 12));
	sprintf(assembly, "pcaddu12i\t%s,\t0x%05x", REG_NAME(op_dest->reg), op_src2->imm);
}
