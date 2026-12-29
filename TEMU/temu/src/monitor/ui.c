#include "monitor.h"
#include "temu.h"
#include "watchpoint.h"
#include "expr.h"
#include "golden_trace.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <readline/readline.h>
#include <readline/history.h>

/* Keep a single "x" command from generating an unbounded amount of output. */
#define X_MAX_WORDS 1000000U

void cpu_exec(uint32_t);
void display_reg(void);

/* We use the `readline' library to provide more flexibility to read from stdin. */
char *rl_gets(void) {
	static char *line_read = NULL;

	if (line_read) {
		free(line_read);
		line_read = NULL;
	}

	line_read = readline("(temu) ");

	if (line_read && *line_read) {
		add_history(line_read);
	}

	return line_read;
}

static char *skip_spaces(char *text) {
	if (text == NULL) {
		return NULL;
	}
	while (*text != '\0' && isspace((unsigned char)*text)) {
		text ++;
	}
	return text;
}

static char *trim_right(char *text) {
	size_t len;

	if (text == NULL) {
		return NULL;
	}

	len = strlen(text);
	while (len > 0 && isspace((unsigned char)text[len - 1])) {
		text[len - 1] = '\0';
		len --;
	}
	return text;
}

/* Return the next whitespace-delimited token and advance *cursor. */
static char *take_token(char **cursor) {
	char *p;
	char *start;

	if (cursor == NULL || *cursor == NULL) {
		return NULL;
	}

	p = skip_spaces(*cursor);
	if (*p == '\0') {
		*cursor = p;
		return NULL;
	}

	start = p;
	while (*p != '\0' && !isspace((unsigned char)*p)) {
		p ++;
	}
	if (*p != '\0') {
		*p = '\0';
		p ++;
	}

	*cursor = p;
	return start;
}

/* Trim and return the remainder after the tokens already consumed. */
static char *trim_rest(char *text) {
	text = skip_spaces(text);
	text = trim_right(text);
	if (text != NULL && *text != '\0') {
		return text;
	}
	return NULL;
}

static bool parse_u32(const char *text, uint32_t *value) {
	char *end = NULL;
	unsigned long long parsed;

	if (text == NULL || *text == '\0' || value == NULL) {
		return false;
	}

	/* A count/id is unsigned; do not let strtoull wrap "-1". */
	if (*text == '-') {
		return false;
	}

	errno = 0;
	parsed = strtoull(text, &end, 10);
	if (errno == ERANGE || end == text || *end != '\0' || parsed > UINT32_MAX) {
		return false;
	}

	*value = (uint32_t)parsed;
	return true;
}

static char *copy_string(const char *text) {
	size_t size = strlen(text) + 1;
	char *copy = malloc(size);

	if (copy != NULL) {
		memcpy(copy, text, size);
	}
	return copy;
}

static int cmd_help(char *args);

static int cmd_c(char *args) {
	if (args != NULL) {
		printf("Usage: c\n");
		return 0;
	}
	cpu_exec((uint32_t)-1);
	return 0;
}

static int cmd_q(char *args) {
	(void)args;
	golden_trace_close();
	return -1;
}

static int cmd_si(char *args) {
	uint32_t steps = 1;
	char *cursor = args;
	char *token = take_token(&cursor);
	char *extra = trim_rest(cursor);

	if (token != NULL) {
		if (!parse_u32(token, &steps) || steps == 0) {
			printf("Usage: si [N]  (N is a positive integer; default 1)\n");
			return 0;
		}
	}

	if (extra != NULL) {
		printf("Usage: si [N]  (N is a positive integer; default 1)\n");
		return 0;
	}

	cpu_exec(steps);
	return 0;
}

static int cmd_info(char *args) {
	char *cursor;
	char *subcommand;
	char *extra;

	if (args == NULL) {
		printf("Usage: info r | info w\n");
		return 0;
	}

	cursor = args;
	subcommand = take_token(&cursor);
	extra = trim_rest(cursor);
	if (subcommand == NULL || extra != NULL) {
		printf("Usage: info r | info w\n");
		return 0;
	}

	if (strcmp(subcommand, "r") == 0) {
		display_reg();
	}
	else if (strcmp(subcommand, "w") == 0) {
		wp_display();
	}
	else {
		printf("Unknown info subcommand '%s'. Usage: info r | info w\n", subcommand);
	}
	return 0;
}

static int cmd_p(char *args) {
	uint32_t value;
	bool success = false;
	char *expression;

	if (args == NULL) {
		printf("Usage: p EXPR\n");
		return 0;
	}

	expression = copy_string(args);
	if (expression == NULL) {
		printf("Out of memory while evaluating expression.\n");
		return 0;
	}

	value = expr(expression, &success);
	free(expression);

	if (!success) {
		printf("Invalid expression: %s\n", args);
		return 0;
	}

	printf("Expression %s:\t0x%08x\t%u\n", args, (unsigned)value, (unsigned)value);
	return 0;
}

static int cmd_x(char *args) {
	char *cursor;
	char *count_token;
	char *expression_text;
	char *expression;
	uint32_t count;
	uint32_t address;
	uint32_t physical_start;
	uint64_t byte_count;
	bool success = false;
	uint32_t i;

	if (args == NULL) {
		printf("Usage: x N EXPR\n");
		return 0;
	}

	cursor = args;
	count_token = take_token(&cursor);
	expression_text = trim_rest(cursor);

	if (count_token == NULL || expression_text == NULL) {
		printf("Usage: x N EXPR\n");
		return 0;
	}

	if (!parse_u32(count_token, &count) || count > X_MAX_WORDS) {
		printf("Usage: x N EXPR  (0 <= N <= %u)\n", (unsigned)X_MAX_WORDS);
		return 0;
	}

	expression = copy_string(expression_text);
	if (expression == NULL) {
		printf("Out of memory while evaluating expression.\n");
		return 0;
	}

	address = expr(expression, &success);
	free(expression);

	if (!success) {
		printf("Invalid expression: %s\n", expression_text);
		return 0;
	}

	/* LoongArch32 TEMU maps virtual to physical by clearing bit 31. */
	physical_start = address & 0x7fffffffU;
	byte_count = (uint64_t)count * 4U;

	if (byte_count > 0
			&& (uint64_t)physical_start + byte_count > (uint64_t)HW_MEM_SIZE) {
		printf("Address range 0x%08x.. is outside simulated memory.\n", (unsigned)address);
		return 0;
	}

	for (i = 0; i < count; i ++) {
		uint32_t display_address = address + i * 4U;
		uint32_t physical_address = physical_start + i * 4U;
		uint32_t word = mem_read(physical_address, 4);

		printf("0x%08x:\t0x%08x\n", (unsigned)display_address, (unsigned)word);
	}

	return 0;
}

static int cmd_w(char *args) {
	int no;

	if (args == NULL) {
		printf("Usage: w EXPR\n");
		return 0;
	}

	no = wp_add(args);
	if (no >= 0) {
		printf("Watchpoint %d: %s\n", no, args);
	}
	else if (no == -2) {
		printf("No free watchpoint slot.\n");
	}
	else {
		printf("Invalid expression: %s\n", args);
	}
	return 0;
}

static int cmd_d(char *args) {
	char *cursor = args;
	char *token = take_token(&cursor);
	char *extra = trim_rest(cursor);
	uint32_t number;
	int no;

	if (token == NULL || extra != NULL || !parse_u32(token, &number)
			|| number > (uint32_t)INT_MAX) {
		printf("Usage: d N  (N is a watchpoint number)\n");
		return 0;
	}

	no = (int)number;
	if (wp_delete(no)) {
		printf("Watchpoint %d deleted.\n", no);
	}
	else {
		printf("No watchpoint %d.\n", no);
	}
	return 0;
}

static struct {
	char *name;
	char *description;
	int (*handler) (char *);
} cmd_table [] = {
	{ "help", "display this help, or help for one command", cmd_help },
	{ "c", "continue the execution of the program", cmd_c },
	{ "si", "single-step N instructions (default 1)", cmd_si },
	{ "info", "info r: registers; info w: watchpoints", cmd_info },
	{ "p", "evaluate a debugger expression", cmd_p },
	{ "x", "scan N four-byte words from an expression address", cmd_x },
	{ "w", "set a watchpoint for an expression", cmd_w },
	{ "d", "delete a watchpoint by number", cmd_d },
	{ "q", "exit TEMU", cmd_q }
};

#define NR_CMD (sizeof(cmd_table) / sizeof(cmd_table[0]))

static int cmd_help(char *args) {
	char *cursor = args;
	char *arg = take_token(&cursor);
	int i;

	if (arg == NULL) {
		printf("Commands:\n");
		for (i = 0; i < NR_CMD; i ++) {
			printf("  %-4s %s\n", cmd_table[i].name, cmd_table[i].description);
		}
		return 0;
	}

	for (i = 0; i < NR_CMD; i ++) {
		if (strcmp(arg, cmd_table[i].name) == 0) {
			printf("%s - %s\n", cmd_table[i].name, cmd_table[i].description);
			return 0;
		}
	}

	printf("Unknown command '%s'\n", arg);
	return 0;
}

void ui_mainloop(void) {
	while (1) {
		char *line = rl_gets();
		char *cursor;
		char *cmd;
		char *args;
		int i;

		if (line == NULL) {
			/* EOF (Ctrl-D): exit cleanly instead of dereferencing NULL. */
			break;
		}

		cursor = line;
		cmd = take_token(&cursor);
		if (cmd == NULL) {
			continue;
		}
		args = trim_rest(cursor);

		for (i = 0; i < NR_CMD; i ++) {
			if (strcmp(cmd, cmd_table[i].name) == 0) {
				if (cmd_table[i].handler(args) < 0) {
					return;
				}
				break;
			}
		}

		if (i == NR_CMD) {
			printf("Unknown command '%s'\n", cmd);
		}
	}
}
