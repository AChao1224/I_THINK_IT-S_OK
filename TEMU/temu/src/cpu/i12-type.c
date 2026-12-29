#include "helper.h"
#include "monitor.h"
#include "reg.h"

extern uint32_t instr;
extern char assembly[80];

/* sign-extend a 12-bit immediate without relying on signed overflow */
static int32_t sign_extend12(uint32_t imm) {
	return (int32_t)(imm & 0x7FF) - (int32_t)(imm & 0x800);
}

/* decode 2RI12 instruction: rd = instr[4:0], rj = instr[9:5], imm12 = instr[21:10] */
static void decode_i12_type(uint32_t instr, bool signed_imm) {

	uint32_t imm = (instr >> 10) & 0x00000FFF;

	op_src1->type = OP_TYPE_REG;
	op_src1->reg = (instr >> 5) & 0x0000001F;
	op_src1->val = reg_w(op_src1->reg);

	op_src2->type = OP_TYPE_IMM;
	op_src2->imm = imm;
	op_src2->val = signed_imm ? (uint32_t)sign_extend12(imm) : imm;

	op_dest->type = OP_TYPE_REG;
	op_dest->reg = instr & 0x0000001F;
}

make_helper(ori) {

	decode_i12_type(instr, false);
	reg_write(op_dest->reg, op_src1->val | op_src2->imm);
	sprintf(assembly, "ori\t%s,\t%s,\t0x%03x", REG_NAME(op_dest->reg), REG_NAME(op_src1->reg), op_src2->imm);
}

make_helper(andi) {

	decode_i12_type(instr, false);
	reg_write(op_dest->reg, op_src1->val & op_src2->imm);
	sprintf(assembly, "andi\t%s,\t%s,\t0x%03x", REG_NAME(op_dest->reg), REG_NAME(op_src1->reg), op_src2->imm);
}

make_helper(addi_w) {

	decode_i12_type(instr, true);
	reg_write(op_dest->reg, op_src1->val + op_src2->val);
	sprintf(assembly, "addi.w\t%s,\t%s,\t%d", REG_NAME(op_dest->reg), REG_NAME(op_src1->reg), (int32_t)op_src2->val);
}

make_helper(slti) {

	decode_i12_type(instr, true);
	reg_write(op_dest->reg, ((int32_t)op_src1->val < (int32_t)op_src2->val) ? 1U : 0U);
	sprintf(assembly, "slti\t%s,\t%s,\t%d", REG_NAME(op_dest->reg), REG_NAME(op_src1->reg), (int32_t)op_src2->val);
}

/* 2RI12 load/store: effective address = GR[rj] + sign-extend(si12). */
static void decode_ls_type(uint32_t instr) {

	decode_i12_type(instr, true);
}

static uint32_t ls_effective_addr(void) {
	return (op_src1->val + op_src2->val) & 0x7FFFFFFFU;
}

make_helper(ld_b) {

	uint32_t value;

	decode_ls_type(instr);
	value = mem_read(ls_effective_addr(), 1) & 0xFFU;
	if (value & 0x80U) {
		value |= 0xFFFFFF00U;
	}
	reg_write(op_dest->reg, value);
	sprintf(assembly, "ld.b\t%s,\t%s,\t%d", REG_NAME(op_dest->reg), REG_NAME(op_src1->reg), (int32_t)op_src2->val);
}

make_helper(ld_w) {

	decode_ls_type(instr);
	reg_write(op_dest->reg, mem_read(ls_effective_addr(), 4));
	sprintf(assembly, "ld.w\t%s,\t%s,\t%d", REG_NAME(op_dest->reg), REG_NAME(op_src1->reg), (int32_t)op_src2->val);
}

make_helper(st_b) {

	decode_ls_type(instr);
	mem_write(ls_effective_addr(), 1, reg_w(op_dest->reg) & 0xFFU);
	sprintf(assembly, "st.b\t%s,\t%s,\t%d", REG_NAME(op_dest->reg), REG_NAME(op_src1->reg), (int32_t)op_src2->val);
}

make_helper(st_w) {

	decode_ls_type(instr);
	mem_write(ls_effective_addr(), 4, reg_w(op_dest->reg));
	sprintf(assembly, "st.w\t%s,\t%s,\t%d", REG_NAME(op_dest->reg), REG_NAME(op_src1->reg), (int32_t)op_src2->val);
}
