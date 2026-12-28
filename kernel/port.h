/* What the portable kernel needs from a CPU port (target or host mock). */
#ifndef K_PORT_H
#define K_PORT_H

#include "kernel.h"

uint32_t port_irq_save(void);
void port_irq_restore(uint32_t key);
bool port_irq_was_masked(uint32_t key);
bool port_in_isr(void);
void port_yield(void);                  /* request a context switch */
void port_idle(void);
void port_start(void) __attribute__((noreturn));
void port_tick_start(void);
uint32_t *port_stack_init(uint32_t *stack, size_t words, k_task_fn entry, void *arg);

/* Entry points the port calls back into. */
void k_tick_isr(void);
void k_on_first_switch(void);
void k_switch_context(void);

#endif
