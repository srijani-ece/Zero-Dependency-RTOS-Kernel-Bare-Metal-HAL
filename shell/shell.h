/* Line-based diagnostics CLI with bounded input. One task owns a shell_t. */
#ifndef SHELL_H
#define SHELL_H

#include <stdbool.h>
#include "fmt.h"
#include "pool.h"
#include "ringbuf.h"

#define SHELL_LINE_MAX 48u      /* including the terminating NUL */

typedef struct {
    fmt_out_t out;
    const pool_t *pool;         /* may be NULL */
    const ringbuf_t *rx;        /* may be NULL */
    size_t len;
    bool discarding;            /* line too long: drop until end of line */
    bool last_was_cr;
    uint32_t overflows;
    char line[SHELL_LINE_MAX];
} shell_t;

void shell_init(shell_t *sh, fmt_out_t out, const pool_t *pool, const ringbuf_t *rx);
void shell_prompt(const shell_t *sh);
void shell_input(shell_t *sh, char c);

#endif
