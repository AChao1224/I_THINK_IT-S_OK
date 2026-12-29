#include "golden_trace.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void record(uint32_t pc, uint32_t instr, int dest, uint32_t value) {
	uint32_t gpr[32];

	memset(gpr, 0, sizeof(gpr));
	if (dest >= 0 && dest < 32) {
		gpr[dest] = value;
	}
	golden_trace_record(pc, instr, gpr);
}

int main(void) {
	int rd = -1;
	FILE *fp;
	char actual[1024];
	size_t got;
	const char expected[] =
		"80000000\t\t\t12\t\t\t12345000\n"
		"80000004\t\t\t12\t\t\t12345678\n"
		"80000008\t\t\t12\t\t\t12345678\n"
		"8000000c\t\t\t14\t\t\t12345efc\n"
		"80000018\t\t\t14\t\t\tdeadbeef\n"
		"8000001c\t\t\t13\t\t\t12345679\n"
		"80000024\t\t\t14\t\t\t00000020\n";

	/* Destination decoding for the LoongArch32 Level 2 subset. */
	assert(golden_trace_decode_dest(0x142468acU, &rd) && rd == 12);	/* lu12i.w t0,0x12345 */
	assert(golden_trace_decode_dest(0x0399e18cU, &rd) && rd == 12);	/* ori t0,t0,0x678 */
	assert(golden_trace_decode_dest(0x0015358eU, &rd) && rd == 14);	/* or t2,t0,t1 */
	assert(golden_trace_decode_dest(0x288001aeU, &rd) && rd == 14);	/* ld.w t2,0(t1) */
	assert(golden_trace_decode_dest(0x0280058dU, &rd) && rd == 13);	/* addi.w t1,t0,1 */
	assert(golden_trace_decode_dest(0x03800400U, &rd) && rd == 0);		/* ori r0,r0,1 */
	assert(golden_trace_decode_dest(0x0017358eU, &rd) && rd == 14);	/* sll.w t2,t0,t1 */

	/* Branch/store/trap/unknown instructions must be filtered. */
	assert(!golden_trace_decode_dest(0x5800058dU, &rd));	/* beq t0,t1,1 */
	assert(!golden_trace_decode_dest(0x298001acU, &rd));	/* st.w t0,0(t1) */
	assert(!golden_trace_decode_dest(0x290001acU, &rd));	/* st.b t0,0(t1) */
	assert(!golden_trace_decode_dest(0xfc000000U, &rd));	/* unknown opcode */
	assert(!golden_trace_decode_dest(0x80000000U, &rd));	/* TEMU trap */

	assert(golden_trace_is_excluded(0x5800058dU));
	assert(golden_trace_is_excluded(0x298001acU));
	assert(golden_trace_is_excluded(0x290001acU));
	assert(golden_trace_is_excluded(0x80000000U));
	assert(!golden_trace_is_excluded(0x142468acU));

	golden_trace_init();

	/* Register-writing instructions. */
	record(0x80000000U, 0x142468acU, 12, 0x12345000U);	/* lu12i.w t0,0x12345 */
	record(0x80000004U, 0x0399e18cU, 12, 0x12345678U);	/* ori t0,t0,0x678 */
	/* Same value again: the write must still be logged. */
	record(0x80000008U, 0x0399e18cU, 12, 0x12345678U);	/* ori t0,t0,0x678 */

	record(0x8000000cU, 0x0015358eU, 14, 0x12345efcU);	/* or t2,t0,t1 */

	/* Branch/store must not appear. */
	record(0x80000010U, 0x298001acU, -1, 0);			/* st.w t0,0(t1) */
	record(0x80000014U, 0x5800058dU, -1, 0);			/* beq t0,t1,1 */

	record(0x80000018U, 0x288001aeU, 14, 0xdeadbeefU);	/* ld.w t2,0(t1) */
	record(0x8000001cU, 0x0280058dU, 13, 0x12345679U);	/* addi.w t1,t0,1 */

	/* Writing r0 is ignored. */
	record(0x80000020U, 0x03800400U, 0, 1U);			/* ori r0,r0,1 */
	record(0x80000024U, 0x0017358eU, 14, 0x00000020U);	/* sll.w t2,t0,t1 */
	record(0x80000028U, 0x290001acU, -1, 0);			/* st.b t0,0(t1) */
	record(0x8000002cU, 0xfc000000U, -1, 0);			/* unknown opcode */
	record(0x80000030U, 0x80000000U, -1, 0);			/* TEMU trap */

	golden_trace_close();

	fp = fopen("goldentrace.txt", "rb");
	assert(fp != NULL);
	got = fread(actual, 1, sizeof(actual) - 1, fp);
	fclose(fp);
	actual[got] = '\0';

	if (strcmp(actual, expected) != 0) {
		fprintf(stderr, "Golden Trace mismatch.\n--- expected ---\n%s--- actual ---\n%s",
				expected, actual);
		return 1;
	}

	printf("golden_trace_test: PASS\n");
	return 0;
}
