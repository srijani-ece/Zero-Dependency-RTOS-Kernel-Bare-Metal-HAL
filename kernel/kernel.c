/* Public API: context checks + critical sections around the portable core. */
#include "kernel.h"
#include "port.h"
#include "kcore.h"
#include "fault.h"
#include "watchdog.h"

static volatile bool s_started;
static k_tcb_t s_idle;
static uint32_t s_idle_stack[128] __attribute__((aligned(8)));

static bool can_block(uint32_t key)
{
    return s_started && !port_in_isr() && !port_irq_was_masked(key);
}

static void reschedule_locked(void)
{
    if (s_started && kc_need_switch()) {
        port_yield();
    }
}

/* Unlocks; if the caller was queued, the switch happens at the unlock. */
static k_status_t finish_wait(k_status_t st, uint32_t key)
{
    k_tcb_t *self = g_current;
    reschedule_locked();
    port_irq_restore(key);
    return (st == K_PENDING) ? self->wake_result : st;
}

static void idle_task(void *arg)
{
    (void)arg;
    for (;;) {
        wdt_kick();                 /* starves (by design) if the CPU is hogged */
        port_idle();
    }
}

void k_init(void)
{
    s_started = false;
    kc_reset();
}

static k_status_t create(k_tcb_t *tcb, const char *name, k_task_fn entry, void *arg,
                         unsigned prio, uint32_t *stack, size_t words)
{
    uint32_t key = port_irq_save();
    k_status_t st = kc_task_add(tcb, name, prio, stack, words);
    if (st == K_OK) {
        tcb->sp = port_stack_init(tcb->stack_base, tcb->stack_words, entry, arg);
        reschedule_locked();
    }
    port_irq_restore(key);
    return st;
}

k_status_t k_task_create(k_tcb_t *tcb, const char *name, k_task_fn entry, void *arg,
                         unsigned prio, uint32_t *stack, size_t stack_words)
{
    if ((entry == NULL) || (prio == K_PRIO_IDLE) || port_in_isr()) {
        return K_ERR_PARAM;
    }
    return create(tcb, name, entry, arg, prio, stack, stack_words);
}

void k_start(void)
{
    (void)port_irq_save();          /* port_start() re-enables */
    if (create(&s_idle, "idle", idle_task, NULL, K_PRIO_IDLE, s_idle_stack,
               sizeof s_idle_stack / sizeof s_idle_stack[0]) != K_OK) {
        k_panic("cannot create idle task", "kernel");
    }
    kc_switch();
    port_start();
}

/* Runs inside SVC, just before the first task's context is loaded. */
void k_on_first_switch(void)
{
    uint32_t key = port_irq_save();
    s_started = true;
    port_tick_start();
    reschedule_locked();
    port_irq_restore(key);
}

/* Runs inside PendSV with interrupts masked. */
void k_switch_context(void)
{
    if (!kc_stack_ok(g_current)) {
        k_panic("stack overflow", g_current->name);
    }
    kc_switch();
}

void k_tick_isr(void)
{
    uint32_t key = port_irq_save();
    kc_tick();
    reschedule_locked();
    port_irq_restore(key);
}

void k_task_exit(void)
{
    uint32_t key = port_irq_save();
    if (g_current->held != NULL) {
        k_panic("task exited holding a mutex", g_current->name);
    }
    kc_exit();
    reschedule_locked();
    port_irq_restore(key);
    for (;;) {
        port_idle();
    }
}

k_tcb_t *k_current(void)        { return g_current; }
uint32_t k_ticks(void)          { return g_kc.ticks; }
uint32_t k_switch_count(void)   { return g_kc.switches; }

bool k_task_info(size_t index, k_task_info_t *out)
{
    uint32_t key = port_irq_save();
    if ((out == NULL) || (index >= g_kc.ntasks)) {
        port_irq_restore(key);
        return false;
    }
    const k_tcb_t *t = g_kc.tasks[index];
    out->name = t->name;
    out->state = t->state;
    out->base_prio = t->base_prio;
    out->eff_prio = t->eff_prio;
    out->run_ticks = t->run_ticks;
    out->stack_words = t->stack_words;
    port_irq_restore(key);
    out->stack_free_words = kc_stack_free_words(t);  /* scan unlocked */
    return true;
}

k_status_t k_delay(uint32_t ticks)
{
    uint32_t key = port_irq_save();
    if (!can_block(key)) {
        port_irq_restore(key);
        return K_ERR_CONTEXT;
    }
    k_status_t st = kc_delay(ticks);
    return finish_wait(st, key);
}

void k_yield(void)
{
    uint32_t key = port_irq_save();
    if (s_started && !port_in_isr()) {
        kc_yield();
        reschedule_locked();
    }
    port_irq_restore(key);
}

k_status_t k_sem_init(k_sem_t *s, uint32_t initial, uint32_t max)
{
    if ((s == NULL) || (max == 0u) || (initial > max)) {
        return K_ERR_PARAM;
    }
    s->waiters.head = NULL;
    s->waiters.tail = NULL;
    s->count = initial;
    s->max = max;
    return K_OK;
}

k_status_t k_sem_take(k_sem_t *s, uint32_t timeout)
{
    if (s == NULL) {
        return K_ERR_PARAM;
    }
    uint32_t key = port_irq_save();
    if ((timeout != 0u) && !can_block(key)) {
        port_irq_restore(key);
        return K_ERR_CONTEXT;
    }
    k_status_t st = kc_sem_take(s, timeout);
    return finish_wait(st, key);
}

k_status_t k_sem_give(k_sem_t *s)
{
    if (s == NULL) {
        return K_ERR_PARAM;
    }
    uint32_t key = port_irq_save();
    k_status_t st = kc_sem_give(s);
    reschedule_locked();
    port_irq_restore(key);
    return st;
}

void k_mutex_init(k_mutex_t *m)
{
    m->waiters.head = NULL;
    m->waiters.tail = NULL;
    m->owner = NULL;
    m->next_held = NULL;
}

k_status_t k_mutex_lock(k_mutex_t *m, uint32_t timeout)
{
    if (m == NULL) {
        return K_ERR_PARAM;
    }
    uint32_t key = port_irq_save();
    if (port_in_isr() || (g_current == NULL) || !s_started ||
        ((timeout != 0u) && !can_block(key))) {
        port_irq_restore(key);
        return K_ERR_CONTEXT;
    }
    k_status_t st = kc_mutex_lock(m, timeout);
    return finish_wait(st, key);
}

k_status_t k_mutex_unlock(k_mutex_t *m)
{
    if (m == NULL) {
        return K_ERR_PARAM;
    }
    uint32_t key = port_irq_save();
    if (port_in_isr() || !s_started) {
        port_irq_restore(key);
        return K_ERR_CONTEXT;
    }
    k_status_t st = kc_mutex_unlock(m);
    reschedule_locked();
    port_irq_restore(key);
    return st;
}
