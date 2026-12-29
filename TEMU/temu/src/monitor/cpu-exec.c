#include "monitor.h"
#include "helper.h"
#include "golden_trace.h"
#include "watchpoint.h"

/* The assembly code of instructions executed is only output to the screen
 * when the number of instructions executed is less than this value.
 * This is useful when you use the `si' command.
 * You can modify this value as you want.
 */
#define MAX_INSTR_TO_PRINT 10

int temu_state = STOP;

void exec(uint32_t);

char assembly[80];
char asm_buf[128];

void print_bin_instr(uint32_t pc) {
	int i;
	int l = sprintf(asm_buf, "%8x:   ", pc);
	for(i = 3; i >= 0; i --) {
		l += sprintf(asm_buf + l, "%02x ", instr_fetch(pc + i, 1));
	}
	sprintf(asm_buf + l, "%*.s", 8, "");
}

/* Simulate how the LoongArch32 CPU works. */
void cpu_exec(volatile uint32_t n) {
	
	uint32_t pc;
	if(temu_state == END) {
		printf("Program execution has ended. To restart the program, exit TEMU and run again.\n");
		return;
	}
	temu_state = RUNNING;

#ifdef DEBUG
	volatile uint32_t n_temp = n;
#endif

	for(; n > 0; n --) {

		uint32_t trace_pc = cpu.pc;
		pc = cpu.pc & 0x7FFFFFFF;  //map the virtual address to the physical address, e.g. the highest bit in cpu.pc are cleared
		uint32_t trace_instr = instr_fetch(pc, 4);
		
#ifdef DEBUG
		uint32_t pc_temp = pc;
		if((n & 0xffff) == 0) {
			
			fputc('.', stderr);
		}
#endif

		/* Execute one instruction, including instruction fetch,
		 * instruction decode, and the actual execution. */
		exec(pc);

		cpu.pc += 4;

		/*
		 * Golden Trace hook (C's module). Record after the register
		 * writeback, using the architectural PC of this instruction.
		 */
		uint32_t trace_gpr[32];
		for(int i = 0; i < 32; i ++) {
			trace_gpr[i] = cpu.gpr[i]._32;
		}
		golden_trace_record(trace_pc, trace_instr, trace_gpr);

#ifdef DEBUG
		print_bin_instr(pc_temp);
		strcat(asm_buf, assembly);
		Log_write("%s\n", asm_buf);
		if(n_temp < MAX_INSTR_TO_PRINT) {
			printf("%s\n", asm_buf);
		}
#endif

		/*
		 * B's watchpoint module inspects all active expressions after
		 * each instruction. It prints the trigger message and updates
		 * its saved value; the CPU loop sets STOP and returns.
		 */
		if(temu_state == RUNNING && wp_check_all()) {
			temu_state = STOP;
			return;
		}


		if(temu_state != RUNNING) { return; }
	}

	if(temu_state == RUNNING) { temu_state = STOP; }
}
