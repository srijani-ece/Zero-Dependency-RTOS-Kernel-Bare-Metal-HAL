/* Panic / fault reporting. Override fault_hook() to reset or log. */
#ifndef FAULT_H
#define FAULT_H

#include <stdint.h>

typedef struct {
    const char *reason;
    const char *task;
    uint32_t pc, lr, xpsr;   /* zero unless a CPU fault with a readable frame */
    uint32_t cfsr, hfsr;     /* zero on ARMv6-M */
} fault_info_t;

void fault_hook(const fault_info_t *info);   /* weak; runs with IRQs off */
void fault_report(const fault_info_t *info) __attribute__((noreturn));
void k_panic(const char *reason, const char *task) __attribute__((noreturn));

#endif
