#include "watchpoint.h"
#include "expr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NR_WP 32

static WP wp_pool[NR_WP];
static WP *head = NULL;
static WP *free_ = NULL;

void init_wp_pool(void) {
    int i;

    /* Make repeated initialisation safe (the unit tests call it often). */
    for (i = 0; i < NR_WP; i ++) {
        if (wp_pool[i].expression != NULL) {
            free(wp_pool[i].expression);
            wp_pool[i].expression = NULL;
        }
        wp_pool[i].NO = i;
        wp_pool[i].old_value = 0;
        wp_pool[i].next = &wp_pool[i + 1];
    }
    wp_pool[NR_WP - 1].next = NULL;

    head = NULL;
    free_ = wp_pool;
}

static void insert_active(WP *wp) {
    WP **link = &head;

    /* Keep the active list ordered by watchpoint number for stable output. */
    while (*link != NULL && (*link)->NO < wp->NO) {
        link = &(*link)->next;
    }
    wp->next = *link;
    *link = wp;
}

int wp_add(const char *expression) {
    bool success = false;
    uint32_t value;
    char *copy;
    size_t size;
    WP *wp;

    if (expression == NULL || expression[0] == '\0') {
        return -1;
    }

    value = expr((char *)expression, &success);
    if (!success) {
        return -1;
    }
    if (free_ == NULL) {
        return -2;
    }

    size = strlen(expression) + 1;
    copy = malloc(size);
    if (copy == NULL) {
        return -2;
    }
    memcpy(copy, expression, size);

    wp = free_;
    free_ = free_->next;

    wp->expression = copy;
    wp->old_value = value;
    wp->next = NULL;
    insert_active(wp);

    return wp->NO;
}

void wp_display(void) {
    WP *wp;
    bool found = false;

    for (wp = head; wp != NULL; wp = wp->next) {
        printf("Watchpoint %d: %s\n", wp->NO,
                wp->expression != NULL ? wp->expression : "");
        found = true;
    }
    if (!found) {
        printf("No watchpoints.\n");
    }
}

bool wp_delete(int no) {
    WP **link = &head;
    WP *wp;

    if (no < 0 || no >= NR_WP) {
        return false;
    }

    while (*link != NULL && (*link)->NO != no) {
        link = &(*link)->next;
    }
    if (*link == NULL) {
        return false;
    }

    wp = *link;
    *link = wp->next;

    free(wp->expression);
    wp->expression = NULL;
    wp->old_value = 0;
    wp->next = free_;
    free_ = wp;

    return true;
}

bool wp_check_all(void) {
    WP *wp;
    bool triggered = false;

    for (wp = head; wp != NULL; wp = wp->next) {
        bool success = false;
        uint32_t value;

        value = expr(wp->expression, &success);
        if (!success) {
            /* A stored expression was valid when added.  If it somehow
             * becomes un-evaluable, skip it rather than abort the debugger. */
            continue;
        }
        if (value != wp->old_value) {
            printf("Watchpoint %d triggered: %s (0x%08x -> 0x%08x)\n",
                    wp->NO, wp->expression,
                    (unsigned)wp->old_value, (unsigned)value);
            /* Update before returning so the next "c" does not re-trigger. */
            wp->old_value = value;
            triggered = true;
        }
    }

    return triggered;
}
