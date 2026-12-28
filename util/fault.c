/* Target implementation (the host tests supply their own k_panic). */
#include "fault.h"
#include "fmt.h"
#include "uart.h"

__attribute__((weak)) void fault_hook(const fault_info_t *info)
{
    (void)info;
}

static void put(void *ctx, char c)
{
    (void)ctx;
    uart_putc(c);
}

void fault_report(const fault_info_t *info)
{
    const fmt_out_t o = { put, NULL };

    __asm__ volatile("cpsid i" ::: "memory");
    fmt_str(&o, "\r\nPANIC: ");
    fmt_str(&o, info->reason);
    fmt_str(&o, " task=");
    fmt_str(&o, info->task);
    if (info->pc != 0u) {
        fmt_str(&o, " pc=");
        fmt_hex32(&o, info->pc);
        fmt_str(&o, " lr=");
        fmt_hex32(&o, info->lr);
        fmt_str(&o, " cfsr=");
        fmt_hex32(&o, info->cfsr);
        fmt_str(&o, " hfsr=");
        fmt_hex32(&o, info->hfsr);
    }
    fmt_str(&o, "\r\n");
    fault_hook(info);
    for (;;) {                  /* a real watchdog would reset us here */
    }
}

void k_panic(const char *reason, const char *task)
{
    const fault_info_t info = { .reason = reason, .task = task };
    fault_report(&info);
}
