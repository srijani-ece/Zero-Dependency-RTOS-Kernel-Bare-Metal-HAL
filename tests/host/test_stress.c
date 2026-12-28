/* Random operations on the core; every invariant is re-checked after each. */
#include "kcore.h"
#include "test.h"

#define N  8
#define NM 3
#define NS 2
static k_tcb_t T[N];
static uint32_t St[N][64] __attribute__((aligned(8)));
static k_mutex_t M[NM];
static k_sem_t Sm[NS];

static unsigned occurrences(const k_list_t *l, const k_tcb_t *t)
{
    unsigned n = 0;
    const k_tcb_t *prev = NULL;
    for (const k_tcb_t *p = l->head; p != NULL; prev = p, p = p->q_next) {
        if (p->q_prev != prev) return 99;               /* broken back-link */
        if (p == t) n++;
    }
    return (l->tail == prev) ? n : 99;
}

static bool sorted(const k_list_t *l)
{
    for (const k_tcb_t *p = l->head; p && p->q_next; p = p->q_next)
        if (p->eff_prio < p->q_next->eff_prio) return false;
    return true;
}

static bool invariants(void)
{
    unsigned f0 = (unsigned)g_fails;
    CHECK(g_current == kc_highest() && g_current->state == K_TASK_READY);

    for (unsigned p = 0; p < K_PRIO_LEVELS; p++)
        CHECK((g_kc.ready[p].head != NULL) == ((g_kc.ready_bitmap >> p & 1u) != 0));

    for (int i = 0; i < N; i++) {
        const k_tcb_t *t = &T[i];
        unsigned ready = 0, waiting = 0, timed = 0;
        for (unsigned p = 0; p < K_PRIO_LEVELS; p++) {
            unsigned c = occurrences(&g_kc.ready[p], t);
            if (c) CHECK(p == t->eff_prio);
            ready += c;
        }
        for (int m = 0; m < NM; m++) waiting += occurrences(&M[m].waiters, t);
        for (int s = 0; s < NS; s++) waiting += occurrences(&Sm[s].waiters, t);
        for (const k_tcb_t *q = g_kc.timers; q; q = q->t_next) timed += (q == t);

        CHECK(ready == (t->state == K_TASK_READY));
        CHECK(waiting == (t->state == K_TASK_BLOCKED_SEM ||
                          t->state == K_TASK_BLOCKED_MUTEX));
        CHECK(timed == t->in_timer);
        if (t->state == K_TASK_SLEEPING) CHECK(t->in_timer);
        if (t->state == K_TASK_BLOCKED_MUTEX)
            CHECK(t->wait_mutex && occurrences(&t->wait_mutex->waiters, t) == 1);
        if (t->state == K_TASK_BLOCKED_SEM)
            CHECK(t->wait_sem && occurrences(&t->wait_sem->waiters, t) == 1);

        /* brute force: base, or the best of anyone blocked on what I own */
        uint8_t want = t->base_prio;
        for (int j = 0; j < N; j++)
            if (T[j].state == K_TASK_BLOCKED_MUTEX && T[j].wait_mutex->owner == t &&
                T[j].eff_prio > want)
                want = T[j].eff_prio;
        CHECK(t->eff_prio == want);
    }
    for (int m = 0; m < NM; m++) {
        CHECK(sorted(&M[m].waiters));
        if (M[m].owner == NULL) { CHECK(M[m].waiters.head == NULL); continue; }
        unsigned held = 0;
        for (const k_mutex_t *h = M[m].owner->held; h; h = h->next_held) held += (h == &M[m]);
        CHECK(held == 1);
    }
    for (int s = 0; s < NS; s++) {
        CHECK(sorted(&Sm[s].waiters));
        if (Sm[s].waiters.head) CHECK(Sm[s].count == 0);
    }
    for (const k_tcb_t *q = g_kc.timers; q && q->t_next; q = q->t_next)
        CHECK(q->wake_tick - g_kc.ticks <= q->t_next->wake_tick - g_kc.ticks);
    return g_fails == f0;
}

void test_stress(void)
{
    unsigned long timeouts = 0, deadlocks = 0, boosts = 0;
    for (uint32_t seed = 1; seed <= 40; seed++) {
        uint32_t rng = seed * 2654435761u;
        k_init();
        g_kc.ticks = UINT32_MAX - (prng(&rng) % 500u);
        for (int m = 0; m < NM; m++) k_mutex_init(&M[m]);
        for (int s = 0; s < NS; s++) CHECK(k_sem_init(&Sm[s], 1, 2) == K_OK);
        for (int i = 0; i < N; i++) {
            unsigned prio = (i == 0) ? 0 : 1 + prng(&rng) % 5;  /* T[0] = idle */
            CHECK(kc_task_add(&T[i], "r", prio, St[i], 64) == K_OK);
        }
        kc_switch();
        for (int op = 0; op < 5000; op++) {
            k_tcb_t *self = g_current;
            bool idle = (self == &T[0]);
            k_mutex_t *m = &M[prng(&rng) % NM];
            k_sem_t *s = &Sm[prng(&rng) % NS];
            uint32_t to = (prng(&rng) % 3 == 0) ? K_WAIT_FOREVER : prng(&rng) % 12;
            uint32_t pick = prng(&rng) % 16;
            k_status_t r = K_OK;
            if (idle) {                              /* idle never blocks */
                if (pick < 4) (void)kc_sem_give(s); else kc_tick();
            } else if (pick < 4)  { r = kc_mutex_lock(m, to); }
            else if (pick < 8)    { if (self->held) CHECK(kc_mutex_unlock(self->held) == K_OK);
                                    else r = kc_mutex_lock(m, to); }
            else if (pick == 8)   { r = kc_sem_take(s, to); }
            else if (pick == 9)   { (void)kc_sem_give(s); }
            else if (pick == 10)  { (void)kc_delay(prng(&rng) % 8); }
            else if (pick == 11)  { kc_yield(); }
            else                  { kc_tick(); }
            if (r == K_ERR_DEADLOCK) deadlocks++;
            kc_switch();
            for (int i = 0; i < N; i++) {
                if (T[i].eff_prio > T[i].base_prio) boosts++;
                if (T[i].wake_result == K_ERR_TIMEOUT) { timeouts++; T[i].wake_result = K_OK; }
            }
            if (!invariants()) {
                printf("  seed=%u op=%d\n", seed, op);
                return;
            }
        }
    }
    printf("  stress: 200000 ops, timeouts=%lu deadlocks_refused=%lu boosted_samples=%lu\n",
           timeouts, deadlocks, boosts);
    CHECK(timeouts > 100 && deadlocks > 100 && boosts > 1000);   /* paths were hit */
}
