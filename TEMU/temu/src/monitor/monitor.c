#include "temu.h"
#include "golden_trace.h"

#define ENTRY_START 0x80000000

char *exec_file;

void init_regex();
void init_wp_pool();
void init_ddr3();

FILE *log_fp = NULL;

static void init_log() {
	log_fp = fopen("log.txt", "w");
	Assert(log_fp, "Can not open 'log.txt'");
}

static void welcome() {
	printf("Welcome to TEMU!\nThe executable is %s.\nFor help, type \"help\"\n",
			exec_file);
}

void init_monitor(int argc, char *argv[]) {
	/* Perform some global initialization */

	/* Open the log file. */
	exec_file = (argc > 1) ? argv[1] : "(no program)";
	init_log();

	/* Open the Golden Trace output file. */
	golden_trace_init();

	/* Compile the regular expressions. */
	init_regex();

	/* Initialize the watchpoint pool. */
	init_wp_pool();

	/* Display welcome message. */
	welcome();
}

static void load_entry() {
	int ret;

	uint32_t text_addr = ENTRY_START & 0x7FFFFFFF;
	uint32_t data_addr = (ENTRY_START + 0x10000) & 0x7FFFFFFF;

	FILE *fp = fopen("inst.bin", "rb");
	Assert(fp, "Can not open 'inst.bin'");
	fseek(fp, 0, SEEK_END);
	size_t file_size = ftell(fp);
	fseek(fp, 0, SEEK_SET);
	if (file_size > (size_t)(HW_MEM_SIZE - text_addr)) {
		fclose(fp);
		Assert(0, "'inst.bin' is larger than simulated memory");
	}
	ret = fread((void *)(hw_mem + text_addr), file_size, 1, fp);  // load .text segment to memory address 0x00000000
	fclose(fp);
	assert(ret == 1);

	fp = fopen("data.bin", "rb");
	Assert(fp, "Can not open 'data.bin'");
	fseek(fp, 0, SEEK_END);
	file_size = ftell(fp);
	fseek(fp, 0, SEEK_SET);
	if (file_size > (size_t)(HW_MEM_SIZE - data_addr)) {
		fclose(fp);
		Assert(0, "'data.bin' is larger than simulated memory");
	}
	ret = fread((void *)(hw_mem + data_addr), file_size, 1, fp); // load .data segment to memory address 0x00010000
	(void)ret;
	fclose(fp);
}

void restart() {
	/* Perform some initialization to restart a program */

	/* Reset architectural GPR/PC state before reloading the program. */
	memset(&cpu, 0, sizeof(cpu));

	/* Read the entry code into memory. */
	load_entry();

	/* Set the initial instruction pointer. */
	cpu.pc = ENTRY_START;

	/* Initialize DRAM. */
	init_ddr3();
}
