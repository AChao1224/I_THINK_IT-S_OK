/*
 * Minimal readline replacement for C's portable regression tests.
 * It does not print a prompt; commands are read one line at a time from
 * stdin so tests can feed a script without depending on libreadline.
 */
#include <readline/readline.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *readline(const char *prompt) {
	char buffer[512];
	size_t len;

	(void)prompt;

	if (fgets(buffer, (int)sizeof(buffer), stdin) == NULL) {
		return NULL;
	}

	len = strlen(buffer);
	while (len > 0 && (buffer[len - 1] == '\n' || buffer[len - 1] == '\r')) {
		buffer[len - 1] = '\0';
		len --;
	}

	return strdup(buffer);
}

void add_history(const char *line) {
	(void)line;
}
