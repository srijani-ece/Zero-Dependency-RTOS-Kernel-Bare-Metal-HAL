#include "shell.h"
#include "kernel.h"

static const char *state_name(k_state_t s)
{
    switch (s) {
    case K_TASK_READY:         return "ready";
    case K_TASK_SLEEPING:      return "sleep";
    case K_TASK_BLOCKED_SEM:   return "sem";
    case K_TASK_BLOCKED_MUTEX: return "mutex";
    case K_TASK_DEAD:          return "dead";
    default:                   return "?";
    }
}

static bool streq(const char *a, const char *b)
{
    while ((*a != '\0') && (*a == *b)) {
        a++;
        b++;
    }
    return *a == *b;
}

static void cmd_tasks(const shell_t *sh)
{
    k_task_info_t t;
    for (size_t i = 0; k_task_info(i, &t); i++) {
        fmt_pad(&sh->out, t.name, 8);
        fmt_pad(&sh->out, state_name(t.state), 6);
        fmt_kv(&sh->out, "base", t.base_prio);
        fmt_kv(&sh->out, "eff", t.eff_prio);
        fmt_kv(&sh->out, "stack_free", (uint32_t)t.stack_free_words);
        fmt_kv(&sh->out, "of", (uint32_t)t.stack_words);
        fmt_str(&sh->out, "\r\n");
    }
}

static void cmd_mem(const shell_t *sh)
{
    pool_stats_t s;
    if (sh->pool == NULL) {
        fmt_str(&sh->out, "no pool\r\n");
        return;
    }
    pool_get_stats(sh->pool, &s);
    fmt_kv(&sh->out, "block", (uint32_t)s.block_size);
    fmt_kv(&sh->out, "count", (uint32_t)s.count);
    fmt_kv(&sh->out, "in_use", s.in_use);
    fmt_kv(&sh->out, "peak", s.peak);
    fmt_kv(&sh->out, "allocs", s.allocs);
    fmt_kv(&sh->out, "frees", s.frees);
    fmt_kv(&sh->out, "fails", s.fails);
    fmt_kv(&sh->out, "bad_frees", s.bad_frees);
    fmt_kv(&sh->out, "corrupt", s.corrupt);
    fmt_str(&sh->out, "\r\n");
}

static void cmd_stats(const shell_t *sh)
{
    k_task_info_t t;
    fmt_kv(&sh->out, "ticks", k_ticks());
    fmt_kv(&sh->out, "switches", k_switch_count());
    fmt_kv(&sh->out, "rx_dropped", (sh->rx != NULL) ? rb_dropped(sh->rx) : 0u);
    fmt_kv(&sh->out, "line_overflows", sh->overflows);
    fmt_str(&sh->out, "\r\n");
    for (size_t i = 0; k_task_info(i, &t); i++) {
        fmt_pad(&sh->out, t.name, 8);
        fmt_kv(&sh->out, "run_ticks", t.run_ticks);
        fmt_str(&sh->out, "\r\n");
    }
}

static void run_line(shell_t *sh)
{
    char *cmd = sh->line;
    size_t n = sh->len;

    while ((n > 0u) && (cmd[n - 1u] == ' ')) {
        n--;
    }
    cmd[n] = '\0';
    while (*cmd == ' ') {
        cmd++;
    }

    if (*cmd == '\0') {
        return;
    } else if (streq(cmd, "help")) {
        fmt_str(&sh->out, "commands: tasks mem stats help\r\n");
    } else if (streq(cmd, "tasks")) {
        cmd_tasks(sh);
    } else if (streq(cmd, "mem")) {
        cmd_mem(sh);
    } else if (streq(cmd, "stats")) {
        cmd_stats(sh);
    } else {
        fmt_str(&sh->out, "unknown command (try help)\r\n");
    }
}

void shell_init(shell_t *sh, fmt_out_t out, const pool_t *pool, const ringbuf_t *rx)
{
    sh->out = out;
    sh->pool = pool;
    sh->rx = rx;
    sh->len = 0;
    sh->discarding = false;
    sh->last_was_cr = false;
    sh->overflows = 0;
}

void shell_prompt(const shell_t *sh)
{
    fmt_str(&sh->out, "> ");
}

void shell_input(shell_t *sh, char c)
{
    bool was_cr = sh->last_was_cr;
    sh->last_was_cr = (c == '\r');

    if ((c == '\n') && was_cr) {
        return;                                 /* second half of CRLF */
    }
    if ((c == '\r') || (c == '\n')) {
        fmt_str(&sh->out, "\r\n");
        if (sh->discarding) {
            sh->discarding = false;             /* never run a truncated line */
            fmt_str(&sh->out, "line too long\r\n");
        } else {
            run_line(sh);
        }
        sh->len = 0;
        shell_prompt(sh);
        return;
    }
    if (sh->discarding) {
        return;
    }
    if ((c == '\b') || (c == 0x7F)) {
        if (sh->len > 0u) {
            sh->len--;
            fmt_str(&sh->out, "\b \b");
        }
        return;
    }
    if ((c < ' ') || (c > '~')) {
        return;                                 /* ignore controls/non-ASCII */
    }
    if (sh->len >= SHELL_LINE_MAX - 1u) {
        sh->discarding = true;
        sh->overflows++;
        return;
    }
    sh->line[sh->len++] = c;
    sh->out.putc(sh->out.ctx, c);               /* echo */
}
