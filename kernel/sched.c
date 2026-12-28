#include "kcore.h"

kcore_t g_kc;
k_tcb_t *g_current;

/* ---- intrusive list helpers ------------------------------------------- */

static void list_insert_before(k_list_t *l, k_tcb_t *pos, k_tcb_t *t)
{
    t->q_next = pos;
    t->q_prev = (pos != NULL) ? pos->q_prev : l->tail;
    if (t->q_prev != NULL) {
        t->q_prev->q_next = t;
    } else {
        l->head = t;
    }
    if (pos != NULL) {
        pos->q_prev = t;
    } else {
        l->tail = t;
    }
}

static void list_remove(k_list_t *l, k_tcb_t *t)
{
    if (t->q_prev != NULL) {
        t->q_prev->q_next = t->q_next;
    } else {
        l->head = t->q_next;
    }
    if (t->q_next != NULL) {
        t->q_next->q_prev = t->q_prev;
    } else {
        l->tail = t->q_prev;
    }
    t->q_next = NULL;
    t->q_prev = NULL;
}

static void ready_add(k_tcb_t *t, bool front)
{
    k_list_t *l = &g_kc.ready[t->eff_prio];
    list_insert_before(l, front ? l->head : NULL, t);
    g_kc.ready_bitmap |= (1u << t->eff_prio);
}

static void ready_remove(k_tcb_t *t)
{
    k_list_t *l = &g_kc.ready[t->eff_prio];
    list_remove(l, t);
    if (l->head == NULL) {
        g_kc.ready_bitmap &= ~(1u << t->eff_prio);
    }
}

void kc_wait_insert(k_list_t *l, k_tcb_t *t)
{
    k_tcb_t *pos = l->head;
    while ((pos != NULL) && (pos->eff_prio >= t->eff_prio)) {
        pos = pos->q_next;
    }
    list_insert_before(l, pos, t);
}

/* ---- timer list ------------------------------------------------------- */

static void timer_add(k_tcb_t *t, uint32_t timeout)
{
    uint32_t now = g_kc.ticks;
    uint32_t rem = (timeout > K_TIMEOUT_MAX) ? K_TIMEOUT_MAX : timeout;
    k_tcb_t *prev = NULL;
    k_tcb_t *pos = g_kc.timers;

    t->wake_tick = now + rem;       /* unsigned wrap is intentional */
    while ((pos != NULL) && ((pos->wake_tick - now) <= rem)) {
        prev = pos;
        pos = pos->t_next;
    }
    t->t_prev = prev;
    t->t_next = pos;
    if (prev != NULL) {
        prev->t_next = t;
    } else {
        g_kc.timers = t;
    }
    if (pos != NULL) {
        pos->t_prev = t;
    }
    t->in_timer = true;
}

static void timer_remove(k_tcb_t *t)
{
    if (t->t_prev != NULL) {
        t->t_prev->t_next = t->t_next;
    } else {
        g_kc.timers = t->t_next;
    }
    if (t->t_next != NULL) {
        t->t_next->t_prev = t->t_prev;
    }
    t->t_next = NULL;
    t->t_prev = NULL;
    t->in_timer = false;
}

/* ---- state transitions ------------------------------------------------ */

void kc_block(k_tcb_t *t, k_state_t state, uint32_t timeout)
{
    ready_remove(t);
    t->state = state;
    t->wake_result = K_PENDING;
    if (timeout != K_WAIT_FOREVER) {
        timer_add(t, timeout);
    }
}

void kc_unblock(k_tcb_t *t, k_status_t result)
{
    if (t->in_timer) {
        timer_remove(t);
    }
    if (t->state == K_TASK_BLOCKED_SEM) {
        list_remove(&t->wait_sem->waiters, t);
        t->wait_sem = NULL;
    } else if (t->state == K_TASK_BLOCKED_MUTEX) {
        list_remove(&t->wait_mutex->waiters, t);
        t->wait_mutex = NULL;
    }
    t->state = K_TASK_READY;
    t->wake_result = result;
    ready_add(t, false);
}

void kc_set_eff_prio(k_tcb_t *t, uint8_t prio)
{
    if (t->state == K_TASK_READY) {
        ready_remove(t);
        t->eff_prio = prio;
        ready_add(t, t == g_current);   /* the runner keeps its turn */
    } else if (t->state == K_TASK_BLOCKED_SEM) {
        list_remove(&t->wait_sem->waiters, t);
        t->eff_prio = prio;
        kc_wait_insert(&t->wait_sem->waiters, t);
    } else if (t->state == K_TASK_BLOCKED_MUTEX) {
        list_remove(&t->wait_mutex->waiters, t);
        t->eff_prio = prio;
        kc_wait_insert(&t->wait_mutex->waiters, t);
    } else {
        t->eff_prio = prio;
    }
}

/* ---- core API --------------------------------------------------------- */

void kc_reset(void)
{
    for (size_t i = 0; i < K_PRIO_LEVELS; i++) {
        g_kc.ready[i].head = NULL;
        g_kc.ready[i].tail = NULL;
    }
    for (size_t i = 0; i < K_MAX_TASKS; i++) {
        g_kc.tasks[i] = NULL;
    }
    g_kc.ready_bitmap = 0;
    g_kc.timers = NULL;
    g_kc.ntasks = 0;
    g_kc.ticks = 0;
    g_kc.switches = 0;
    g_current = NULL;
}

/* Registers a task and paints its stack. The caller then sets t->sp. */
k_status_t kc_task_add(k_tcb_t *t, const char *name, unsigned prio,
                       uint32_t *stack, size_t words)
{
    size_t slot;

    words &= ~(size_t)1u;           /* keep the stack top 8-byte aligned */
    if ((t == NULL) || (stack == NULL) || (prio >= K_PRIO_LEVELS) ||
        (words < K_STACK_MIN_WORDS) || (((uintptr_t)stack & 7u) != 0u)) {
        return K_ERR_PARAM;
    }
    for (slot = 0; slot < g_kc.ntasks; slot++) {
        if (g_kc.tasks[slot] == t) {
            /* A TCB may be reused only once it is dead and switched out. */
            if ((t->state != K_TASK_DEAD) || (t == g_current)) {
                return K_ERR_PARAM;
            }
            break;
        }
    }
    if (slot == K_MAX_TASKS) {
        return K_ERR_OVERFLOW;
    }

    for (size_t i = 0; i < words; i++) {
        stack[i] = (i < K_STACK_CANARY_WORDS) ? K_STACK_CANARY : K_STACK_FILL;
    }
    t->sp = stack + words;
    t->stack_base = stack;
    t->stack_words = words;
    t->name = (name != NULL) ? name : "?";
    t->state = K_TASK_READY;
    t->base_prio = (uint8_t)prio;
    t->eff_prio = (uint8_t)prio;
    t->in_timer = false;
    t->wake_result = K_OK;
    t->wake_tick = 0;
    t->run_ticks = 0;
    t->q_next = t->q_prev = NULL;
    t->t_next = t->t_prev = NULL;
    t->wait_sem = NULL;
    t->wait_mutex = NULL;
    t->held = NULL;

    g_kc.tasks[slot] = t;
    if (slot == g_kc.ntasks) {
        g_kc.ntasks++;
    }
    ready_add(t, false);
    return K_OK;
}

k_tcb_t *kc_highest(void)
{
    if (g_kc.ready_bitmap == 0u) {
        return NULL;                /* cannot happen once idle exists */
    }
    return g_kc.ready[31u - (uint32_t)__builtin_clz(g_kc.ready_bitmap)].head;
}

bool kc_need_switch(void)
{
    return kc_highest() != g_current;
}

void kc_switch(void)
{
    k_tcb_t *next = kc_highest();
    if ((next != NULL) && (next != g_current)) {
        g_current = next;
        g_kc.switches++;
    }
}

void kc_tick(void)
{
    g_kc.ticks++;
    if (g_current != NULL) {
        g_current->run_ticks++;
    }

    while ((g_kc.timers != NULL) &&
           ((int32_t)(g_kc.ticks - g_kc.timers->wake_tick) >= 0)) {
        k_tcb_t *t = g_kc.timers;
        k_state_t was = t->state;
        k_mutex_t *m = t->wait_mutex;

        kc_unblock(t, (was == K_TASK_SLEEPING) ? K_OK : K_ERR_TIMEOUT);
        if (was == K_TASK_BLOCKED_MUTEX) {
            kc_pi_update(m->owner); /* owner may lose an inherited priority */
        }
    }

    /* Round-robin among equals, only if nothing higher is waiting to run. */
    if ((g_current != NULL) && (g_current->state == K_TASK_READY) &&
        (kc_highest() == g_current) && (g_current->q_next != NULL)) {
        k_tcb_t *t = g_current;
        ready_remove(t);
        ready_add(t, false);
    }
}

k_status_t kc_delay(uint32_t ticks)
{
    if (ticks == 0u) {
        kc_yield();
        return K_OK;
    }
    if (ticks > K_TIMEOUT_MAX) {
        ticks = K_TIMEOUT_MAX;      /* a delay is never "forever" */
    }
    kc_block(g_current, K_TASK_SLEEPING, ticks);
    return K_PENDING;
}

void kc_yield(void)
{
    if ((g_current != NULL) && (g_current->state == K_TASK_READY)) {
        k_tcb_t *t = g_current;
        ready_remove(t);
        ready_add(t, false);
    }
}

void kc_exit(void)
{
    ready_remove(g_current);
    g_current->state = K_TASK_DEAD;
}

bool kc_stack_ok(const k_tcb_t *t)
{
    for (size_t i = 0; i < K_STACK_CANARY_WORDS; i++) {
        if (t->stack_base[i] != K_STACK_CANARY) {
            return false;
        }
    }
    return ((uintptr_t)t->sp >= (uintptr_t)(t->stack_base + K_STACK_CANARY_WORDS)) &&
           ((uintptr_t)t->sp <= (uintptr_t)(t->stack_base + t->stack_words));
}

size_t kc_stack_free_words(const k_tcb_t *t)
{
    size_t i = K_STACK_CANARY_WORDS;
    while ((i < t->stack_words) && (t->stack_base[i] == K_STACK_FILL)) {
        i++;
    }
    return i - K_STACK_CANARY_WORDS;
}
