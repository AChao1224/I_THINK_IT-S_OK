#ifndef __EXPR_H__
#define __EXPR_H__

#include "common.h"

/*
 * B's expression module.
 *
 * eval_expr() is the unified interface used by the p/x commands and by
 * watchpoints.  It returns true and stores the 32-bit result in *value;
 * malformed input, unknown registers and division by zero return false
 * without asserting or aborting the debugger.
 *
 * expr() is the original framework-compatible wrapper.
 */
bool eval_expr(const char *expression, uint32_t *value);
uint32_t expr(char *expression, bool *success);

/* Initialisation hook called from init_monitor().  The hand-written
 * tokenizer does not need precompiled patterns; the symbol is kept so the
 * existing monitor startup code does not have to change. */
void init_regex(void);

#endif
