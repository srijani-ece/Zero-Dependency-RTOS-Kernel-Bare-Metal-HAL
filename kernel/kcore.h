/*
 * Portable scheduler core. No hardware access, no locking: every function must
 * be called with interrupts masked (kernel.c does that; host tests are serial).
 */
#ifndef K_KCORE_H
#define K_KCORE_H

#include "kernel.h"

typedef struct {
    k_list_t ready[K_PRIO_LEVELS];
    uint32_t ready_bitmap;
    k_tcb_t *timers;              /* sorted by time remaining */
    k_tcb_t *tasks[K_MAX_TASKS];
    size_t ntasks;
    volatile uint32_t ticks;
    uint32_t switches;
} kcore_t;

extern kcore_t g_kc;
extern k_tcb_t *g_current;        /* read by PendSV/SVC */

void kc_reset(void);
k_status_t kc_task_add(k_tcb_t *t, const char *name, unsigned prio,
                       uint32_t *stack, size_t words);
k_tcb_t *kc_highest(void);
bool kc_need_switch(void);
void kc_switch(void);
void kc_tick(void);
k_status_t kc_delay(uint32_t ticks);
void kc_yield(void);
void kc_exit(void);
bool kc_stack_ok(const k_tcb_t *t);
size_t kc_stack_free_words(const k_tcb_t *t);

/* Shared between sched.c and sync.c */
void kc_wait_insert(k_list_t *l, k_tcb_t *t);
void kc_block(k_tcb_t *t, k_state_t state, uint32_t timeout);
void kc_unblock(k_tcb_t *t, k_status_t result);
void kc_set_eff_prio(k_tcb_t *t, uint8_t prio);
void kc_pi_update(k_tcb_t *t);

k_status_t kc_sem_take(k_sem_t *s, uint32_t timeout);
k_status_t kc_sem_give(k_sem_t *s);
k_status_t kc_mutex_lock(k_mutex_t *m, uint32_t timeout);
k_status_t kc_mutex_unlock(k_mutex_t *m);

#endif
