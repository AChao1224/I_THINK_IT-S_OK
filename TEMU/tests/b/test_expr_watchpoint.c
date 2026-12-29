/*
 * Unit tests for B's expression evaluator and watchpoint module.
 *
 * Build (from TEMU/):
 *   gcc -std=gnu99 -Wall -Werror \
 *       -I temu/include -I temu/include/cpu -I temu/include/memory \
 *       -I temu/include/monitor \
 *       tests/b/test_expr_watchpoint.c temu/src/monitor/expr.c \
 *       temu/src/monitor/watchpoint.c temu/src/cpu/reg.c \
 *       -o tests/b/test_expr_watchpoint
 */
#include "temu.h"
#include "expr.h"
#include "watchpoint.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;

static void report_failure(const char *what, const char *expression) {
    printf("FAIL: %s: %s\n", what, expression);
    failures ++;
}

static void expect_value(const char *expression, uint32_t expected) {
    bool success = false;
    uint32_t value = expr((char *)expression, &success);

    if (!success) {
        report_failure("expected a valid expression", expression);
        return;
    }
    if (value != expected) {
        printf("FAIL: %s = 0x%08x, expected 0x%08x\n",
                expression, (unsigned)value, (unsigned)expected);
        failures ++;
    }
}

static void expect_invalid(const char *expression) {
    bool success = true;
    uint32_t value;

    value = expr((char *)expression, &success);
    if (success || value != 0) {
        printf("FAIL: expected invalid expression: %s\n",
                expression != NULL ? expression : "(null)");
        failures ++;
    }
}

static void expect_int(int actual, int expected, const char *what) {
    if (actual != expected) {
        printf("FAIL: %s = %d, expected %d\n", what, actual, expected);
        failures ++;
    }
}

static void expect_true(bool actual, const char *what) {
    if (!actual) {
        printf("FAIL: %s should be true\n", what);
        failures ++;
    }
}

static void expect_false(bool actual, const char *what) {
    if (actual) {
        printf("FAIL: %s should be false\n", what);
        failures ++;
    }
}

static void test_expressions(void) {
    memset(&cpu, 0, sizeof(cpu));
    cpu.pc = 0x80000000;
    cpu.gpr[1]._32 = 0x00000001;   /* $ra / $r1 */
    cpu.gpr[12]._32 = 0x12345678;  /* $t0 */
    cpu.gpr[13]._32 = 0x0000000c;  /* $t1 */
    cpu.gpr[21]._32 = 0x00000021;  /* $u0 / $x */
    cpu.gpr[22]._32 = 0x00000022;  /* $s9 / $fp */
    cpu.gpr[31]._32 = 0x00000031;  /* $s8 */

    /* $zero must read as zero even if some buggy code wrote gpr[0]. */
    cpu.gpr[0]._32 = 0xdeadbeef;

    /* Basic arithmetic and precedence. */
    expect_value("1 + 2 * 3", 7);
    expect_value("(1 + 2) * 3", 9);
    expect_value("10 - 3 - 2", 5);
    expect_value("100 / 5 / 2", 10);
    expect_value("7 % 4", 3);
    expect_value(" 1 + 2 ", 3);
    expect_value("+5", 5);
    expect_value("-1", 0xffffffffu);
    expect_value("2 * -3", 0xfffffffau);
    expect_value("~0", 0xffffffffu);
    expect_value("~0x0f", 0xfffffff0u);

    /* 32-bit wraparound. */
    expect_value("0xffffffff + 1", 0);
    expect_value("0xffffffff + 0xffffffff", 0xfffffffeu);
    expect_value("0x80000000 * 2", 0);
    expect_value("4294967296", 0);
    expect_value("0x100000000", 0);

    /* Comparisons. */
    expect_value("1 + 2 * 3 == 7", 1);
    expect_value("1 + 2 * 3 != 7", 0);
    expect_value("3 < 4", 1);
    expect_value("4 < 3", 0);
    expect_value("3 <= 3", 1);
    expect_value("4 >= 4", 1);
    expect_value("0xffffffff > 0", 1);

    /* Logical operators and precedence. */
    expect_value("1 || 0 && 0", 1);
    expect_value("(1 || 0) && 0", 0);
    expect_value("!0", 1);
    expect_value("!5", 0);
    expect_value("!!7", 1);

    /* && and || short-circuit: the right side is parsed but not
     * evaluated, so a division by zero there is not an error. */
    expect_value("1 || 1 / 0", 1);
    expect_value("1 || 1 % 0", 1);
    expect_value("0 && 1 / 0", 0);
    expect_value("1 || (0 && 1 / 0)", 1);
    expect_value("0 && (1 || 1 / 0)", 0);
    expect_invalid("0 || 1 / 0");
    expect_invalid("1 && 1 / 0");

    /* Bitwise and shifts. */
    expect_value("5 & 3", 1);
    expect_value("5 | 2", 7);
    expect_value("5 ^ 3", 6);
    expect_value("1 << 31", 0x80000000u);
    expect_value("1 << 32", 0);
    expect_value("0xffffffff >> 31", 1);
    expect_value("0xffffffff >> 32", 0);
    expect_value("1 | 2 == 2", 1);  /* == binds tighter than | */

    /* Registers, including aliases and $pc. */
    expect_value("$t0", 0x12345678);
    expect_value("$T0 + 4", 0x1234567c);
    expect_value("$r12", 0x12345678);
    expect_value("$12", 0x12345678);
    expect_value("$ra", 0x00000001);
    expect_value("$RA", 0x00000001);
    expect_value("$r1", 0x00000001);
    expect_value("$ra + 4", 0x00000005);
    expect_value("$t1 == 12", 1);
    expect_value("$zero", 0);
    expect_value("$r0", 0);
    expect_value("$0", 0);
    expect_value("$pc", 0x80000000);
    expect_value("$pc + 4", 0x80000004);
    expect_value("$u0", 0x21);
    expect_value("$s9", 0x22);
    expect_value("$fp", 0x22);
    expect_value("$s8", 0x31);

    /* Invalid input must be reported, never asserted. */
    expect_invalid("");
    expect_invalid("   ");
    expect_invalid("1 +");
    expect_invalid("1 + +");
    expect_invalid("(1 + 2");
    expect_invalid("1 + 2)");
    expect_invalid("()");
    expect_invalid("1 / 0");
    expect_invalid("1 % 0");
    expect_invalid("1 + * 2");
    expect_invalid("0x");
    expect_invalid("0xZZ");
    expect_invalid("$");
    expect_invalid("$bad");
    expect_invalid("12abc");
    expect_invalid("1 = 2");
    expect_invalid("1 &&");
    expect_invalid("1 2");
    expect_invalid("@");
    expect_invalid("1 <<< 2");
    expect_invalid(NULL);

    {
        uint32_t value = 0xdeadbeef;

        if (expr("1", NULL) != 1) {
            report_failure("expr() with a NULL success pointer", "1");
        }
        if (eval_expr("1", NULL)) {
            report_failure("eval_expr() with a NULL value pointer", "1");
        }
        if (eval_expr(NULL, &value) || value != 0xdeadbeef) {
            report_failure("eval_expr() with a NULL expression", "NULL");
        }
    }

    {
        /* A very long token stream and very deep nesting must fail cleanly. */
        char *long_expression = malloc(5000);
        if (long_expression != NULL) {
            memset(long_expression, '1', 4999);
            long_expression[4999] = '\0';
            expect_invalid(long_expression);
            free(long_expression);
        }
    }
}

static void reset_cpu(void) {
    memset(&cpu, 0, sizeof(cpu));
    cpu.pc = 0x80000000;
    cpu.gpr[12]._32 = 0x12345678;
    cpu.gpr[13]._32 = 0x0000000c;
}

static void test_watchpoints(void) {
    int i;

    /* Invalid expressions do not consume a slot. */
    reset_cpu();
    init_wp_pool();
    expect_int(wp_add("bad"), -1, "wp_add(bad)");
    expect_int(wp_add(NULL), -1, "wp_add(NULL)");
    expect_int(wp_add(""), -1, "wp_add(empty)");
    expect_int(wp_add("$t0"), 0, "first valid watchpoint");
    expect_true(wp_delete(0), "wp_delete(0)");
    expect_false(wp_delete(0), "second wp_delete(0)");

    /* Trigger, update and multi-trigger behaviour. */
    reset_cpu();
    init_wp_pool();
    expect_int(wp_add("$t0"), 0, "wp_add($t0)");
    expect_int(wp_add("$t0 + 1"), 1, "wp_add($t0 + 1)");
    expect_int(wp_add("$t1"), 2, "wp_add($t1)");
    expect_false(wp_check_all(), "no change after adding");

    cpu.gpr[12]._32 = 0x12345679;
    expect_true(wp_check_all(), "two watchpoints changed");
    expect_false(wp_check_all(), "values updated after trigger");

    cpu.gpr[13]._32 = 5;
    expect_true(wp_check_all(), "third watchpoint changed");
    expect_false(wp_check_all(), "third value updated");

    expect_true(wp_delete(2), "delete middle watchpoint");
    expect_false(wp_delete(2), "delete middle watchpoint twice");
    expect_false(wp_delete(-1), "delete negative number");
    expect_false(wp_delete(99), "delete out-of-range number");
    expect_true(wp_delete(0), "delete watchpoint 0");
    expect_true(wp_delete(1), "delete watchpoint 1");

    /* Deleted slots are recycled. */
    {
        int reused = wp_add("$t0");
        if (reused < 0 || reused > 2) {
            printf("FAIL: recycled watchpoint number = %d\n", reused);
            failures ++;
        }
    }

    /* $pc watchpoints can be used to emulate a breakpoint. */
    reset_cpu();
    init_wp_pool();
    expect_int(wp_add("$pc == 0x80000004"), 0, "wp_add($pc)");
    expect_false(wp_check_all(), "$pc unchanged");
    cpu.pc = 0x80000004;
    expect_true(wp_check_all(), "$pc changed to target");
    expect_false(wp_check_all(), "$pc trigger is one-shot");

    /* Duplicate numbers, beyond the pool limit, and recovery. */
    reset_cpu();
    init_wp_pool();
    for (i = 0; i < 32; i ++) {
        int no = wp_add("$t0");
        if (no != i) {
            printf("FAIL: watchpoint %d got number %d\n", i, no);
            failures ++;
        }
    }
    expect_int(wp_add("$t0"), -2, "33rd watchpoint");
    expect_false(wp_delete(32), "delete 32");
    expect_true(wp_delete(5), "delete watchpoint 5");
    expect_int(wp_add("$t0"), 5, "reuse watchpoint 5");
    expect_int(wp_add("$t0"), -2, "pool full again");

    for (i = 0; i < 32; i ++) {
        if (!wp_delete(i)) {
            printf("FAIL: could not delete watchpoint %d\n", i);
            failures ++;
        }
    }
    expect_false(wp_delete(0), "pool empty after deleting all");
    {
        int reused = wp_add("$pc");
        if (reused < 0 || reused > 31) {
            printf("FAIL: watchpoint number after emptying pool = %d\n", reused);
            failures ++;
        }
    }
}

int main(void) {
    test_expressions();
    test_watchpoints();

    if (failures != 0) {
        printf("B unit test: FAIL (%d failures)\n", failures);
        return 1;
    }
    printf("B unit test: PASS\n");
    return 0;
}
