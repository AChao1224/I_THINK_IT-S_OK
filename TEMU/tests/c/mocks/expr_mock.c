/*
 * Test-only expression provider used by C's command-layer regression.
 * It deliberately supports only the expressions used by the test script.
 * Production uses teammate B's real monitor/expr.c; it must provide the
 * same expr() contract from include/monitor/expr.h.
 */
#include "expr.h"
#include "temu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void init_regex(void) {
	/* The mock does not use POSIX regular expressions. */
}

static bool parse_number(const char *text, uint32_t *value) {
	char *end = NULL;
	unsigned long parsed;

	if (text == NULL || *text == '\0' || value == NULL) {
		return false;
	}

	parsed = strtoul(text, &end, 0);
	if (end == text || *end != '\0' || parsed > 0xffffffffUL) {
		return false;
	}
	*value = (uint32_t)parsed;
	return true;
}

uint32_t expr(char *expression, bool *success) {
	uint32_t value;

	if (success == NULL) {
		return 0;
	}
	*success = true;

	if (expression == NULL) {
		*success = false;
		return 0;
	}

	if (strcmp(expression, "1 + 2 * 3") == 0) {
		return 7;
	}
	if (strcmp(expression, "$t0") == 0) {
		return cpu.gpr[12]._32;
	}
	if (strcmp(expression, "$t0 == 0x12345678") == 0) {
		return cpu.gpr[12]._32 == 0x12345678U;
	}
	if (strncmp(expression, "$t0 + ", 6) == 0) {
		if (parse_number(expression + 6, &value)) {
			return cpu.gpr[12]._32 + value;
		}
		*success = false;
		return 0;
	}
	if (parse_number(expression, &value)) {
		return value;
	}

	*success = false;
	return 0;
}
