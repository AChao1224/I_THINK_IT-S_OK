#ifndef __WATCHPOINT_H__
#define __WATCHPOINT_H__

#include "common.h"

typedef struct watchpoint {
	int NO;
	struct watchpoint *next;

	/* TODO: Add more members if necessary (expression, last value, ...). */
} WP;

/*
 * Debugger-facing watchpoint interface.
 *
 * The watchpoint implementation lives in watchpoint.c and is owned by
 * teammate B. The command layer in ui.c is deliberately kept independent
 * of the concrete WP pool/list layout by using these four functions.
 *
 * wp_add():
 *   >= 0 : new watchpoint number
 *   -1   : expression is invalid
 *   -2   : no free watchpoint slot
 *
 * wp_display() prints all active watchpoints (or "No watchpoints.").
 * wp_delete() returns true only when the given number existed.
 *
 * wp_check_all() is called by the CPU loop after each instruction. It
 * prints the trigger message itself and returns true when execution
 * should stop. It should update the stored value before returning so a
 * subsequent "c" does not stop on the same change again. The CPU loop is
 * responsible for setting temu_state = STOP before returning.
 */
void wp_display(void);
int wp_add(const char *expression);
bool wp_delete(int no);
bool wp_check_all(void);

#endif
