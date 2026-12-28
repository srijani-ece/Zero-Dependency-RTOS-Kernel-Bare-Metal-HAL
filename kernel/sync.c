/*
 * Semaphores and priority-inheriting mutexes. Release hands the object straight
 * to the top waiter, so a later, lower-priority caller cannot steal it.
 */
#include "kcore.h"

/* effective = max(base, top waiter of every mutex still held) */
static uint8_t inherited_prio(const k_tcb_t *t)
{
    uint8_t p = t->base_prio;
    for (const k_mutex_t *m = t->held; m != NULL; m = m->next_held) {
        if ((m->waiters.head != NULL) && (m->waiters.head->eff_prio > p)) {
            p = m->waiters.head->eff_prio;
        }
    }
    return p;
}

/* Recompute t, then follow the "owner is itself blocked on a mutex" chain. */
void kc_pi_update(k_tcb_t *t)
{
    for (unsigned depth = 0; (t != NULL) && (depth < K_MAX_TASKS); depth++) {
        uint8_t p = inherited_prio(t);
        if (p == t->eff_prio) {
            break;
        }
        kc_set_eff_prio(t, p);
        t = (t->state == K_TASK_BLOCKED_MUTEX) ? t->wait_mutex->owner : NULL;
    }
}

k_status_t kc_sem_take(k_sem_t *s, uint32_t timeout)
{
    if (s->count > 0u) {
        s->count--;
        return K_OK;
    }
    if (timeout == 0u) {
        return K_ERR_TIMEOUT;
    }
    k_tcb_t *self = g_current;
    kc_block(self, K_TASK_BLOCKED_SEM, timeout);
    self->wait_sem = s;
    kc_wait_insert(&s->waiters, self);
    return K_PENDING;
}

k_status_t kc_sem_give(k_sem_t *s)
{
    if (s->waiters.head != NULL) {
        kc_unblock(s->waiters.head, K_OK);
        return K_OK;
    }
    if (s->count >= s->max) {
        return K_ERR_OVERFLOW;
    }
    s->count++;
    return K_OK;
}

static void held_push(k_tcb_t *t, k_mutex_t *m)
{
    m->owner = t;
    m->next_held = t->held;
    t->held = m;
}

static void held_remove(k_tcb_t *t, k_mutex_t *m)
{
    k_mutex_t **link = &t->held;
    while (*link != NULL) {
        if (*link == m) {
            *link = m->next_held;
            break;
        }
        link = &(*link)->next_held;
    }
    m->next_held = NULL;
}

k_status_t kc_mutex_lock(k_mutex_t *m, uint32_t timeout)
{
    k_tcb_t *self = g_current;

    if (m->owner == NULL) {
        held_push(self, m);
        return K_OK;
    }
    if (m->owner == self) {
        return K_ERR_DEADLOCK;      /* not recursive */
    }
    if (timeout == 0u) {
        return K_ERR_TIMEOUT;
    }

    /* Refuse to close a wait-for cycle. */
    const k_tcb_t *t = m->owner;
    for (unsigned depth = 0;
         (t->state == K_TASK_BLOCKED_MUTEX) && (depth < K_MAX_TASKS); depth++) {
        t = t->wait_mutex->owner;
        if (t == self) {
            return K_ERR_DEADLOCK;
        }
    }

    kc_block(self, K_TASK_BLOCKED_MUTEX, timeout);
    self->wait_mutex = m;
    kc_wait_insert(&m->waiters, self);
    kc_pi_update(m->owner);
    return K_PENDING;
}

k_status_t kc_mutex_unlock(k_mutex_t *m)
{
    k_tcb_t *self = g_current;

    if (m->owner != self) {
        return K_ERR_NOT_OWNER;
    }
    held_remove(self, m);

    k_tcb_t *w = m->waiters.head;
    if (w != NULL) {
        kc_unblock(w, K_OK);
        held_push(w, m);
    } else {
        m->owner = NULL;
    }
    kc_pi_update(self);
    if (w != NULL) {
        kc_pi_update(w);
    }
    return K_OK;
}
