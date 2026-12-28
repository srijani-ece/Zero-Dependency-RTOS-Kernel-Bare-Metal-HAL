/* Host mock of port.h. The "IRQ lock" is a recursive mutex, so TSan sees it. */
#define _GNU_SOURCE
#include <pthread.h>
#include "fault.h"
#include "port.h"
#include "test.h"
#include "../../arch/cortex-m/stack_frame.h"

unsigned long g_checks, g_fails;
unsigned g_yields;
bool g_in_isr;
jmp_buf g_start_jmp;
jmp_buf *g_panic_jmp;

static pthread_mutex_t s_lock = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
static _Thread_local uint32_t s_depth;

uint32_t port_irq_save(void)
{
    pthread_mutex_lock(&s_lock);
    return (s_depth++ != 0u) ? 1u : 0u;
}

void port_irq_restore(uint32_t key)
{
    (void)key;
    s_depth--;
    pthread_mutex_unlock(&s_lock);
}

bool port_irq_was_masked(uint32_t key) { return (key & 1u) != 0u; }
bool port_in_isr(void)                 { return g_in_isr; }
void port_yield(void)                  { g_yields++; }
void port_idle(void)                   { }
void port_tick_start(void)             { }

void port_start(void)
{
    /* k_start() leaves "IRQs masked"; on target the CPU unmasks here. */
    port_irq_restore(0);
    k_on_first_switch();
    longjmp(g_start_jmp, 1);
}

uint32_t *port_stack_init(uint32_t *stack, size_t words, k_task_fn entry, void *arg)
{
    return stack_frame_init(stack, words, (uint32_t)(uintptr_t)entry,
                            (uint32_t)(uintptr_t)arg, 0x1001u);
}

void k_panic(const char *reason, const char *task)
{
    if (g_panic_jmp != NULL) {
        longjmp(*g_panic_jmp, 1);
    }
    printf("unexpected panic: %s (%s)\n", reason, task);
    abort();
}
