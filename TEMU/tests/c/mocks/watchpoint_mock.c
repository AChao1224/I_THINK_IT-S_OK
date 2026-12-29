/*
 * Test-only watchpoint provider. B's production watchpoint.c should
 * implement the same four functions from include/monitor/watchpoint.h.
 */
#include "watchpoint.h"
#include "expr.h"

#include <stdio.h>
#include <string.h>

#define MOCK_NR_WP 32
#define MOCK_EXPR_SIZE 128

static bool used[MOCK_NR_WP];
static char expressions[MOCK_NR_WP][MOCK_EXPR_SIZE];
static uint32_t last_value[MOCK_NR_WP];

void init_wp_pool(void) {
	memset(used, 0, sizeof(used));
	memset(expressions, 0, sizeof(expressions));
	memset(last_value, 0, sizeof(last_value));
}

void wp_display(void) {
	int i;
	int found = 0;

	for (i = 0; i < MOCK_NR_WP; i ++) {
		if (used[i]) {
			printf("Watchpoint %d: %s\n", i, expressions[i]);
			found = 1;
		}
	}
	if (!found) {
		printf("No watchpoints.\n");
	}
}

int wp_add(const char *expression) {
	bool success = false;
	uint32_t value;
	int i;

	if (expression == NULL) {
		return -1;
	}

	value = expr((char *)expression, &success);
	if (!success) {
		return -1;
	}

	for (i = 0; i < MOCK_NR_WP; i ++) {
		if (!used[i]) {
			used[i] = true;
			snprintf(expressions[i], sizeof(expressions[i]), "%s", expression);
			last_value[i] = value;
			return i;
		}
	}
	return -2;
}

bool wp_delete(int no) {
	if (no < 0 || no >= MOCK_NR_WP || !used[no]) {
		return false;
	}
	used[no] = false;
	expressions[no][0] = '\0';
	last_value[no] = 0;
	return true;
}

bool wp_check_all(void) {
	int i;

	for (i = 0; i < MOCK_NR_WP; i ++) {
		if (used[i]) {
			bool success = false;
			uint32_t value = expr(expressions[i], &success);

			if (success && value != last_value[i]) {
				printf("Watchpoint %d triggered: %s (0x%08x -> 0x%08x)\n",
						i, expressions[i], (unsigned)last_value[i], (unsigned)value);
				/* Update before returning so a following c does not stop again. */
				last_value[i] = value;
				return true;
			}
		}
	}
	return false;
}
