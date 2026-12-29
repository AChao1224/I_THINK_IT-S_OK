#ifndef __WATCHPOINT_H__
#define __WATCHPOINT_H__

#include "common.h"

typedef struct watchpoint {
    int NO;
    struct watchpoint *next;

    /* B: source expression and the value observed at the last check. */
    char *expression;
    uint32_t old_value;
} WP;

/*
 * Debugger-facing watchpoint interface (B's module).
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
 * re-evaluates every active watchpoint, prints one trigger message per
 * changed watchpoint, updates the saved values, and returns true when
 * execution should stop.  All changed watchpoints are reported before
 * returning; the saved values are updated so a following "c" does not
 * stop on the same change again.  The CPU loop is responsible for
 * setting temu_state = STOP before returning.
 */
void init_wp_pool(void);
void wp_display(void);
int wp_add(const char *expression);
bool wp_delete(int no);
bool wp_check_all(void);

#endif
