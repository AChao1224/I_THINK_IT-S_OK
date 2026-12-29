#include "temu.h"
#include "expr.h"

#include <ctype.h>
#include <stdint.h>
#include <string.h>

/*
 * TEMU debugger expression evaluator (B's module, LoongArch32 Level 2).
 *
 * The starter code used POSIX regular expressions only as a tokenizer.
 * A hand-written lexer is used here instead: it is portable, gives exact
 * error behaviour for malformed input, and never asserts on user input.
 *
 * Supported syntax:
 *   - decimal integers and 0x/0X hexadecimal integers (32-bit wraparound)
 *   - $zero/$ra/$tp/$sp/$a0-$a7/$t0-$t8/$x/$fp/$s0-$s8, plus $0-$31,
 *     $r0-$r31, $u0, $s9 and $pc
 *   - + - * / %, parentheses, unary + - ! ~
 *   - == !=, < <= > >=, && ||, & | ^, << >>
 * Precedence follows C.  All arithmetic is on uint32_t so wrap-around is
 * well defined.  Comparisons and shifts treat values as unsigned 32-bit.
 */

#define EXPR_MAX_LEN 4096
#define EXPR_MAX_TOKENS 512

enum {
    TOK_EOF = 0,
    TOK_NUM = 256,
    TOK_REG,
    TOK_EQ,
    TOK_NE,
    TOK_LE,
    TOK_GE,
    TOK_LAND,
    TOK_LOR,
    TOK_SHL,
    TOK_SHR
};

typedef struct token {
    int type;
    uint32_t value;
    int reg;                     /* 0..31 for GPRs, 32 for $pc */
} Token;

typedef struct parser {
    const Token *tokens;
    int nr_tokens;
    int pos;
    bool failed;
    bool live;                   /* false while parsing a short-circuited RHS */
} Parser;

void init_regex(void) {
    /* No precompiled patterns are needed by the hand-written lexer. */
}

static int hex_digit_value(unsigned char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static int ascii_tolower(int c) {
    if (c >= 'A' && c <= 'Z') {
        return c - 'A' + 'a';
    }
    return c;
}

static bool name_is(const char *name, const char *canonical) {
    size_t i = 0;

    while (name[i] != '\0' && canonical[i] != '\0') {
        if (ascii_tolower((unsigned char)name[i])
                != ascii_tolower((unsigned char)canonical[i])) {
            return false;
        }
        i ++;
    }
    return name[i] == '\0' && canonical[i] == '\0';
}

/* Same names as regfile[] in reg.c, without the leading '$'.  Keeping the
 * table here lets the expression module be linked and tested without reg.c
 * (only the CPU_state `cpu` symbol is needed). */
static const char *const gpr_names[32] = {
    "zero", "ra", "tp", "sp", "a0", "a1", "a2", "a3",
    "a4", "a5", "a6", "a7", "t0", "t1", "t2", "t3",
    "t4", "t5", "t6", "t7", "t8", "x", "fp", "s0",
    "s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8"
};

/* Convert the text after '$' to a GPR index (or 32 for $pc). */
static bool parse_register_name(const char *name, int *index) {
    int i;
    size_t len;
    const char *p;

    if (name == NULL || name[0] == '\0' || index == NULL) {
        return false;
    }

    if (name_is(name, "pc")) {
        *index = 32;
        return true;
    }

    /* LoongArch ABI aliases that are not in the framework's regfile[]. */
    if (name_is(name, "u0")) {
        *index = 21;
        return true;
    }
    if (name_is(name, "s9")) {
        *index = 22;
        return true;
    }

    /* $0 .. $31 and $r0 .. $r31. */
    if (name[0] == 'r' || name[0] == 'R') {
        p = name + 1;
    }
    else if (isdigit((unsigned char)name[0])) {
        p = name;
    }
    else {
        p = NULL;
    }

    if (p != NULL && *p != '\0') {
        unsigned long value = 0;

        while (*p != '\0' && isdigit((unsigned char)*p)) {
            value = value * 10 + (unsigned long)(*p - '0');
            if (value > 31) {
                return false;
            }
            p ++;
        }
        if (*p == '\0') {
            *index = (int)value;
            return true;
        }
        /* Not a pure numeric register (for example "$ra"); fall through
         * to the alias table instead of rejecting it here. */
    }

    len = strlen(name);
    if (len == 0) {
        return false;
    }

    for (i = 0; i < 32; i ++) {
        if (name_is(name, gpr_names[i])) {
            *index = i;
            return true;
        }
    }
    return false;
}

static bool make_token(const char *expression, Token *tokens,
        int max_tokens, int *nr_tokens) {
    const char *p = expression;
    int n = 0;

    if (expression == NULL || tokens == NULL || nr_tokens == NULL) {
        return false;
    }
    if (strlen(expression) > EXPR_MAX_LEN) {
        return false;
    }

    for (;;) {
        Token *t;

        while (*p != '\0' && isspace((unsigned char)*p)) {
            p ++;
        }
        if (*p == '\0') {
            break;
        }
        if (n >= max_tokens - 1) {
            return false;
        }

        t = &tokens[n];
        t->type = 0;
        t->value = 0;
        t->reg = -1;

        if (isdigit((unsigned char)*p)) {
            uint32_t value = 0;

            if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
                p += 2;
                if (hex_digit_value((unsigned char)*p) < 0) {
                    return false;
                }
                while (hex_digit_value((unsigned char)*p) >= 0) {
                    value = value * 16u
                        + (uint32_t)hex_digit_value((unsigned char)*p);
                    p ++;
                }
            }
            else {
                while (isdigit((unsigned char)*p)) {
                    value = value * 10u + (uint32_t)(*p - '0');
                    p ++;
                }
            }
            t->type = TOK_NUM;
            t->value = value;
        }
        else if (*p == '$') {
            char name[64];
            size_t len = 0;
            int reg;

            p ++;
            while (*p != '\0'
                    && (isalnum((unsigned char)*p) || *p == '_')) {
                if (len + 1 >= sizeof(name)) {
                    return false;
                }
                name[len ++] = *p ++;
            }
            name[len] = '\0';
            if (!parse_register_name(name, &reg)) {
                return false;
            }
            t->type = TOK_REG;
            t->reg = reg;
        }
        else {
            switch (*p) {
            case '+': case '-': case '*': case '/': case '%':
            case '(': case ')': case '~': case '^':
                t->type = (unsigned char)*p;
                p ++;
                break;
            case '=':
                if (p[1] != '=') {
                    return false;
                }
                t->type = TOK_EQ;
                p += 2;
                break;
            case '!':
                if (p[1] == '=') {
                    t->type = TOK_NE;
                    p += 2;
                }
                else {
                    t->type = '!';
                    p ++;
                }
                break;
            case '<':
                if (p[1] == '<') {
                    t->type = TOK_SHL;
                    p += 2;
                }
                else if (p[1] == '=') {
                    t->type = TOK_LE;
                    p += 2;
                }
                else {
                    t->type = '<';
                    p ++;
                }
                break;
            case '>':
                if (p[1] == '>') {
                    t->type = TOK_SHR;
                    p += 2;
                }
                else if (p[1] == '=') {
                    t->type = TOK_GE;
                    p += 2;
                }
                else {
                    t->type = '>';
                    p ++;
                }
                break;
            case '&':
                if (p[1] == '&') {
                    t->type = TOK_LAND;
                    p += 2;
                }
                else {
                    t->type = '&';
                    p ++;
                }
                break;
            case '|':
                if (p[1] == '|') {
                    t->type = TOK_LOR;
                    p += 2;
                }
                else {
                    t->type = '|';
                    p ++;
                }
                break;
            default:
                return false;
            }
        }
        n ++;
    }

    tokens[n].type = TOK_EOF;
    tokens[n].value = 0;
    tokens[n].reg = -1;
    *nr_tokens = n;
    return true;
}

static const Token *peek(Parser *p) {
    if (p->pos >= p->nr_tokens) {
        return &p->tokens[p->nr_tokens];
    }
    return &p->tokens[p->pos];
}

static bool accept(Parser *p, int type) {
    if (p->failed || peek(p)->type != type) {
        return false;
    }
    p->pos ++;
    return true;
}

static uint32_t fail(Parser *p) {
    p->failed = true;
    return 0;
}

static uint32_t parse_logical_or(Parser *p);

static uint32_t parse_primary(Parser *p) {
    const Token *t;

    if (p->failed) {
        return 0;
    }
    t = peek(p);

    if (t->type == TOK_NUM) {
        p->pos ++;
        return t->value;
    }
    if (t->type == TOK_REG) {
        p->pos ++;
        if (t->reg == 32) {
            return cpu.pc;
        }
        if (t->reg < 0 || t->reg >= 32) {
            return fail(p);
        }
        if (t->reg == 0) {
            /* $zero is hard-wired to zero even if a buggy caller wrote it. */
            return 0;
        }
        return cpu.gpr[t->reg]._32;
    }
    if (t->type == '(') {
        uint32_t value;

        p->pos ++;
        value = parse_logical_or(p);
        if (p->failed) {
            return 0;
        }
        if (!accept(p, ')')) {
            return fail(p);
        }
        return value;
    }
    return fail(p);
}

static uint32_t parse_unary(Parser *p) {
    if (p->failed) {
        return 0;
    }
    if (accept(p, '-')) {
        return (uint32_t)(0u - parse_unary(p));
    }
    if (accept(p, '+')) {
        return parse_unary(p);
    }
    if (accept(p, '!')) {
        return parse_unary(p) == 0 ? 1u : 0u;
    }
    if (accept(p, '~')) {
        return ~parse_unary(p);
    }
    return parse_primary(p);
}

static uint32_t parse_multiplicative(Parser *p) {
    uint32_t value = parse_unary(p);

    while (!p->failed) {
        uint32_t rhs;

        if (accept(p, '*')) {
            rhs = parse_unary(p);
            value = value * rhs;
        }
        else if (accept(p, '/')) {
            rhs = parse_unary(p);
            if (p->failed) {
                return 0;
            }
            if (rhs == 0) {
                if (p->live) {
                    return fail(p);
                }
                value = 0;
            }
            else {
                value = value / rhs;
            }
        }
        else if (accept(p, '%')) {
            rhs = parse_unary(p);
            if (p->failed) {
                return 0;
            }
            if (rhs == 0) {
                if (p->live) {
                    return fail(p);
                }
                value = 0;
            }
            else {
                value = value % rhs;
            }
        }
        else {
            break;
        }
    }
    return value;
}

static uint32_t parse_additive(Parser *p) {
    uint32_t value = parse_multiplicative(p);

    while (!p->failed) {
        uint32_t rhs;

        if (accept(p, '+')) {
            rhs = parse_multiplicative(p);
            value = value + rhs;
        }
        else if (accept(p, '-')) {
            rhs = parse_multiplicative(p);
            value = value - rhs;
        }
        else {
            break;
        }
    }
    return value;
}

static uint32_t parse_shift(Parser *p) {
    uint32_t value = parse_additive(p);

    while (!p->failed) {
        uint32_t rhs;

        if (accept(p, TOK_SHL)) {
            rhs = parse_additive(p);
            if (rhs >= 32u) {
                value = 0;
            }
            else {
                value = value << rhs;
            }
        }
        else if (accept(p, TOK_SHR)) {
            rhs = parse_additive(p);
            if (rhs >= 32u) {
                value = 0;
            }
            else {
                value = value >> rhs;
            }
        }
        else {
            break;
        }
    }
    return value;
}

static uint32_t parse_relational(Parser *p) {
    uint32_t value = parse_shift(p);

    while (!p->failed) {
        uint32_t rhs;

        if (accept(p, '<')) {
            rhs = parse_shift(p);
            value = (value < rhs) ? 1u : 0u;
        }
        else if (accept(p, '>')) {
            rhs = parse_shift(p);
            value = (value > rhs) ? 1u : 0u;
        }
        else if (accept(p, TOK_LE)) {
            rhs = parse_shift(p);
            value = (value <= rhs) ? 1u : 0u;
        }
        else if (accept(p, TOK_GE)) {
            rhs = parse_shift(p);
            value = (value >= rhs) ? 1u : 0u;
        }
        else {
            break;
        }
    }
    return value;
}

static uint32_t parse_equality(Parser *p) {
    uint32_t value = parse_relational(p);

    while (!p->failed) {
        uint32_t rhs;

        if (accept(p, TOK_EQ)) {
            rhs = parse_relational(p);
            value = (value == rhs) ? 1u : 0u;
        }
        else if (accept(p, TOK_NE)) {
            rhs = parse_relational(p);
            value = (value != rhs) ? 1u : 0u;
        }
        else {
            break;
        }
    }
    return value;
}

static uint32_t parse_bitwise_and(Parser *p) {
    uint32_t value = parse_equality(p);

    while (!p->failed && accept(p, '&')) {
        value = value & parse_equality(p);
    }
    return value;
}

static uint32_t parse_bitwise_xor(Parser *p) {
    uint32_t value = parse_bitwise_and(p);

    while (!p->failed && accept(p, '^')) {
        value = value ^ parse_bitwise_and(p);
    }
    return value;
}

static uint32_t parse_bitwise_or(Parser *p) {
    uint32_t value = parse_bitwise_xor(p);

    while (!p->failed && accept(p, '|')) {
        value = value | parse_bitwise_xor(p);
    }
    return value;
}

static uint32_t parse_logical_and(Parser *p) {
    uint32_t value = parse_bitwise_or(p);

    while (!p->failed && accept(p, TOK_LAND)) {
        bool previous_live = p->live;

        if (value == 0) {
            /* 0 && anything: parse the right side but suppress semantic
             * errors such as division by zero. */
            p->live = false;
            (void)parse_bitwise_or(p);
            p->live = previous_live;
            value = 0;
        }
        else {
            uint32_t rhs = parse_bitwise_or(p);
            value = (rhs != 0) ? 1u : 0u;
        }
    }
    return value;
}

static uint32_t parse_logical_or(Parser *p) {
    uint32_t value = parse_logical_and(p);

    while (!p->failed && accept(p, TOK_LOR)) {
        bool previous_live = p->live;

        if (value != 0) {
            /* 1 || anything: parse the right side but suppress semantic
             * errors such as division by zero. */
            p->live = false;
            (void)parse_logical_and(p);
            p->live = previous_live;
            value = 1;
        }
        else {
            uint32_t rhs = parse_logical_and(p);
            value = (rhs != 0) ? 1u : 0u;
        }
    }
    return value;
}

bool eval_expr(const char *expression, uint32_t *value) {
    Token tokens[EXPR_MAX_TOKENS];
    int nr_tokens = 0;
    Parser parser;
    uint32_t result;

    if (expression == NULL || value == NULL) {
        return false;
    }
    if (!make_token(expression, tokens, EXPR_MAX_TOKENS, &nr_tokens)) {
        return false;
    }

    parser.tokens = tokens;
    parser.nr_tokens = nr_tokens;
    parser.pos = 0;
    parser.failed = false;
    parser.live = true;

    result = parse_logical_or(&parser);
    if (parser.failed) {
        return false;
    }
    if (parser.pos != nr_tokens) {
        return false;
    }

    *value = result;
    return true;
}

uint32_t expr(char *expression, bool *success) {
    uint32_t value = 0;
    bool ok = eval_expr(expression, &value);

    if (success != NULL) {
        *success = ok;
    }
    return ok ? value : 0;
}
