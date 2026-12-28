/* Scheduler, semaphores and priority inheritance, driven step by step. */
#include "kcore.h"
#include "port.h"
#include "test.h"

#define NT 8
static k_tcb_t T[NT];
static uint32_t S[NT][64] __attribute__((aligned(8)));
static void noop(void *a) { (void)a; }

static k_tcb_t *mk(int i, unsigned prio)
{
    CHECK(k_task_create(&T[i], "t", noop, NULL, prio, S[i], 64) == K_OK);
    return &T[i];
}

static void reset(void) { k_init(); }

static void run(k_tcb_t *expect) { kc_switch(); CHECK(g_current == expect); }

static void tick(unsigned n) { while (n--) { kc_tick(); kc_switch(); } }

static void priorities_and_round_robin(void)
{
    reset();
    k_tcb_t *a = mk(0, 2), *b = mk(1, 2), *c = mk(2, 5);
    run(c);
    CHECK(kc_delay(3) == K_PENDING);
    run(a);
    tick(1); CHECK(g_current == b);             /* time slice */
    tick(1); CHECK(g_current == a);
    tick(1); CHECK(g_current == c);             /* woke: preempts */
    CHECK(c->wake_result == K_OK);
    CHECK(kc_delay(100) == K_PENDING);
    kc_switch();
    k_tcb_t *first = g_current;
    kc_yield(); kc_switch();
    CHECK(g_current != first);
    CHECK((g_current == a) || (g_current == b));
}

static void delays_across_wrap(void)
{
    reset();
    g_kc.ticks = UINT32_MAX - 2u;
    k_tcb_t *a = mk(0, 5), *b = mk(1, 4), *idle = mk(2, 1);
    run(a); CHECK(kc_delay(10) == K_PENDING);
    run(b); CHECK(kc_delay(4) == K_PENDING);    /* shorter, sorts first */
    run(idle);
    CHECK(g_kc.timers == b);
    tick(3); CHECK(g_current == idle);
    tick(1); CHECK(g_current == b);
    CHECK(kc_delay(100) == K_PENDING); run(idle);
    tick(5); CHECK(g_current == idle);
    tick(1); CHECK(g_current == a);
}

static void semaphores(void)
{
    reset();
    k_sem_t s;
    CHECK(k_sem_init(&s, 2, 1) == K_ERR_PARAM);
    CHECK(k_sem_init(&s, 1, 2) == K_OK);
    k_tcb_t *lo = mk(0, 2), *mid1 = mk(1, 3), *mid2 = mk(2, 3), *hi = mk(3, 4);
    run(hi);
    CHECK(kc_sem_take(&s, 0) == K_OK);
    CHECK(kc_sem_take(&s, 0) == K_ERR_TIMEOUT);
    CHECK(kc_sem_take(&s, K_WAIT_FOREVER) == K_PENDING);
    run(mid1); CHECK(kc_sem_take(&s, 5) == K_PENDING);
    run(mid2); CHECK(kc_sem_take(&s, K_WAIT_FOREVER) == K_PENDING);
    run(lo);
    CHECK(kc_sem_give(&s) == K_OK); run(hi);    /* priority order */
    CHECK(hi->wake_result == K_OK && s.count == 0);
    CHECK(kc_delay(50) == K_PENDING); run(lo);
    tick(5);                                    /* mid1 times out */
    CHECK(g_current == mid1 && mid1->wake_result == K_ERR_TIMEOUT);
    CHECK(s.waiters.head == mid2 && s.waiters.tail == mid2);
    CHECK(kc_sem_give(&s) == K_OK); CHECK(mid2->wake_result == K_OK);
    CHECK(kc_sem_give(&s) == K_OK);
    CHECK(kc_sem_give(&s) == K_OK);
    CHECK(kc_sem_give(&s) == K_ERR_OVERFLOW && s.count == 2);
}

static void pi_basic_and_errors(void)
{
    reset();
    k_mutex_t m;
    k_mutex_init(&m);
    k_tcb_t *lo = mk(0, 1), *mid = mk(1, 2), *hi = mk(2, 3);
    run(hi);  CHECK(kc_delay(2) == K_PENDING);
    run(mid); CHECK(kc_delay(1) == K_PENDING);
    run(lo);  CHECK(kc_mutex_lock(&m, 0) == K_OK);
    CHECK(kc_mutex_lock(&m, 5) == K_ERR_DEADLOCK);      /* recursive */
    tick(1);  CHECK(g_current == mid);
    CHECK(kc_mutex_unlock(&m) == K_ERR_NOT_OWNER);
    CHECK(kc_mutex_lock(&m, 0) == K_ERR_TIMEOUT);
    tick(1);  CHECK(g_current == hi);
    CHECK(kc_mutex_lock(&m, K_WAIT_FOREVER) == K_PENDING);
    CHECK(lo->eff_prio == 3 && lo->base_prio == 1);
    run(lo);                                            /* boosted over mid */
    CHECK(kc_mutex_unlock(&m) == K_OK);
    CHECK(lo->eff_prio == 1 && m.owner == hi);
    run(hi);
}

/* H(5) -> m2 held by M(3) -> m1 held by L(2); W(4) is an unrelated hog. */
static void pi_chain(uint32_t h_timeout)
{
    reset();
    k_mutex_t m1, m2;
    k_mutex_init(&m1);
    k_mutex_init(&m2);
    k_tcb_t *l = mk(0, 2);
    run(l); CHECK(kc_mutex_lock(&m1, 0) == K_OK);
    k_tcb_t *m = mk(1, 3);
    run(m); CHECK(kc_mutex_lock(&m2, 0) == K_OK);
    CHECK(kc_mutex_lock(&m1, K_WAIT_FOREVER) == K_PENDING);
    CHECK(l->eff_prio == 3);
    run(l);
    k_tcb_t *h = mk(2, 5);
    run(h); CHECK(kc_mutex_lock(&m2, h_timeout) == K_PENDING);
    CHECK(m->eff_prio == 5 && l->eff_prio == 5);        /* transitive */
    run(l);
    k_tcb_t *w = mk(3, 4);
    run(l);                                             /* W cannot preempt */
    if (h_timeout != K_WAIT_FOREVER) {
        tick(h_timeout);
        CHECK(h->wake_result == K_ERR_TIMEOUT);
        CHECK(m->eff_prio == 3 && l->eff_prio == 3);    /* whole chain drops */
        CHECK(g_current == h);
        CHECK(kc_delay(100) == K_PENDING);
        run(w);
        return;
    }
    CHECK(kc_mutex_unlock(&m1) == K_OK);
    CHECK(l->eff_prio == 2);
    run(m); CHECK(m->eff_prio == 5);                    /* H still waits */
    CHECK(kc_mutex_unlock(&m2) == K_OK);
    CHECK(m->eff_prio == 3);
    run(h);
}

static void pi_multiple_held_and_cycles(void)
{
    reset();
    k_mutex_t a, b;
    k_mutex_init(&a);
    k_mutex_init(&b);
    k_tcb_t *o = mk(0, 1);
    run(o);
    CHECK(kc_mutex_lock(&a, 0) == K_OK);
    CHECK(kc_mutex_lock(&b, 0) == K_OK);
    k_tcb_t *x = mk(1, 3);
    run(x); CHECK(kc_mutex_lock(&a, K_WAIT_FOREVER) == K_PENDING);
    run(o);
    k_tcb_t *y = mk(2, 5);
    run(y); CHECK(kc_mutex_lock(&b, K_WAIT_FOREVER) == K_PENDING);
    run(o); CHECK(o->eff_prio == 5);
    CHECK(kc_mutex_unlock(&a) == K_OK);                 /* non-LIFO order */
    CHECK(o->eff_prio == 5 && a.owner == x);
    CHECK(kc_mutex_unlock(&b) == K_OK);
    CHECK(o->eff_prio == 1 && b.owner == y);

    /* y holds b, x holds a: y->a then x->b would deadlock */
    run(y); CHECK(kc_mutex_lock(&a, K_WAIT_FOREVER) == K_PENDING);
    run(x); CHECK(x->eff_prio == 5);
    CHECK(kc_mutex_lock(&b, K_WAIT_FOREVER) == K_ERR_DEADLOCK);
    CHECK(x->state == K_TASK_READY && b.waiters.head == NULL);
}

static void pi_owner_blocked_on_sem(void)
{
    reset();
    k_sem_t s;
    k_mutex_t m;
    CHECK(k_sem_init(&s, 0, 1) == K_OK);
    k_mutex_init(&m);
    k_tcb_t *o = mk(0, 1);
    run(o); CHECK(kc_mutex_lock(&m, 0) == K_OK);
    k_tcb_t *other = mk(1, 2);
    run(other); CHECK(kc_sem_take(&s, K_WAIT_FOREVER) == K_PENDING);
    run(o);     CHECK(kc_sem_take(&s, K_WAIT_FOREVER) == K_PENDING);
    CHECK(s.waiters.head == other);
    k_tcb_t *h = mk(2, 6);
    run(h);     CHECK(kc_mutex_lock(&m, K_WAIT_FOREVER) == K_PENDING);
    CHECK(o->eff_prio == 6 && s.waiters.head == o);     /* re-sorted */
    CHECK(kc_sem_give(&s) == K_OK);
    run(o);
}

/*
 * Before/after inversion, tick-exact, on the real scheduler.
 * L: lock, 10 ticks of work, unlock.  H: sleep 2, lock.  M: sleep 4, 50 ticks.
 */
static unsigned inversion(bool use_mutex)
{
    reset();
    k_sem_t s;
    k_mutex_t m;
    CHECK(k_sem_init(&s, 1, 1) == K_OK);
    k_mutex_init(&m);
    k_tcb_t *l = mk(0, 2), *mid = mk(1, 3), *h = mk(2, 4), *idle = mk(3, 1);
    int pl = 0, pm = 0, ph = 0;
    unsigned work_l = 10, work_m = 50, t0 = 0, waited = 0;

    for (int step = 0; step < 1000 && !waited; step++) {
        kc_switch();
        if (g_current == l) {
            if (pl == 0) {
                if (use_mutex) CHECK(kc_mutex_lock(&m, K_WAIT_FOREVER) == K_OK);
                else           CHECK(kc_sem_take(&s, K_WAIT_FOREVER) == K_OK);
                pl = 1;
            } else if (work_l > 0) {
                work_l--; kc_tick();
            } else {
                if (use_mutex) CHECK(kc_mutex_unlock(&m) == K_OK);
                else           CHECK(kc_sem_give(&s) == K_OK);
                kc_exit();
            }
        } else if (g_current == mid) {
            if (pm == 0) { (void)kc_delay(4); pm = 1; }
            else if (work_m > 0) { work_m--; kc_tick(); }
            else kc_exit();
        } else if (g_current == h) {
            if (ph == 0) { (void)kc_delay(2); ph = 1; }
            else if (ph == 1) {
                t0 = g_kc.ticks;
                k_status_t r = use_mutex ? kc_mutex_lock(&m, K_WAIT_FOREVER)
                                         : kc_sem_take(&s, K_WAIT_FOREVER);
                CHECK(r == K_PENDING);
                ph = 2;
            } else {
                waited = g_kc.ticks - t0;
            }
        } else {
            CHECK(g_current == idle);
            kc_tick();
        }
    }
    return waited;
}

static void lifecycle_and_guards(void)
{
    reset();
    static uint32_t small[32] __attribute__((aligned(8)));
    static k_tcb_t t;
    CHECK(k_task_create(&t, "s", noop, NULL, 3, small, 32) == K_ERR_PARAM);
    CHECK(k_task_create(&t, "s", noop, NULL, 0, S[0], 64) == K_ERR_PARAM);
    CHECK(k_task_create(&t, "s", noop, NULL, 32, S[0], 64) == K_ERR_PARAM);
    CHECK(k_task_create(&t, "s", NULL, NULL, 3, S[0], 64) == K_ERR_PARAM);
    CHECK(k_task_create(&t, "s", noop, NULL, 3, S[0] + 1, 64) == K_ERR_PARAM);

    k_tcb_t *a = mk(0, 3), *b = mk(1, 2);
    CHECK(k_task_create(a, "dup", noop, NULL, 3, S[0], 64) == K_ERR_PARAM);
    run(a); kc_exit();
    CHECK(k_task_create(a, "cur", noop, NULL, 3, S[0], 64) == K_ERR_PARAM);
    run(b);
    size_t n = g_kc.ntasks;
    CHECK(k_task_create(a, "re", noop, NULL, 3, S[0], 64) == K_OK);
    CHECK(g_kc.ntasks == n);

    static k_tcb_t many[K_MAX_TASKS];
    static uint32_t ms[K_MAX_TASKS][64] __attribute__((aligned(8)));
    reset();
    for (size_t i = 0; i < K_MAX_TASKS; i++)
        CHECK(k_task_create(&many[i], "m", noop, NULL, 1, ms[i], 64) == K_OK);
    CHECK(k_task_create(&T[0], "x", noop, NULL, 1, S[0], 64) == K_ERR_OVERFLOW);

    reset();
    a = mk(0, 3);
    CHECK(kc_stack_ok(a));
    CHECK(kc_stack_free_words(a) == 64 - K_STACK_CANARY_WORDS - 16);
    S[0][2] = 0;                 CHECK(!kc_stack_ok(a));
    S[0][2] = K_STACK_CANARY;
    a->sp = S[0] + 3;            CHECK(!kc_stack_ok(a));
    a->stack_words = 62;
    a->sp = S[0] + 63;           CHECK(!kc_stack_ok(a));    /* above top */
    a->stack_words = 64;
    a->sp = S[0] + 4;            CHECK(kc_stack_ok(a));
}

static void public_wrappers(void)
{
    static jmp_buf pj;
    static k_sem_t s;
    static k_mutex_t m;
    reset();
    CHECK(k_sem_init(&s, 0, 1) == K_OK);
    k_mutex_init(&m);
    CHECK(k_delay(1) == K_ERR_CONTEXT);                 /* not started */
    CHECK(k_sem_take(&s, 1) == K_ERR_CONTEXT);
    CHECK(k_sem_take(&s, 0) == K_ERR_TIMEOUT);
    CHECK(k_mutex_lock(&m, 0) == K_ERR_CONTEXT);
    CHECK(k_mutex_unlock(&m) == K_ERR_CONTEXT);
    k_tcb_t *a = mk(0, 3);
    if (setjmp(g_start_jmp) == 0) k_start();
    CHECK(g_current == a);

    g_in_isr = true;
    CHECK(k_sem_take(&s, 1) == K_ERR_CONTEXT);
    CHECK(k_mutex_lock(&m, 0) == K_ERR_CONTEXT);
    CHECK(k_mutex_unlock(&m) == K_ERR_CONTEXT);
    CHECK(k_task_create(&T[1], "i", noop, NULL, 3, S[1], 64) == K_ERR_PARAM);
    CHECK(k_sem_give(&s) == K_OK);                      /* ISR-safe */
    g_in_isr = false;

    uint32_t key = port_irq_save();                     /* caller masked IRQs */
    CHECK(k_delay(1) == K_ERR_CONTEXT);
    port_irq_restore(key);

    unsigned y = g_yields;
    (void)mk(1, 7);
    CHECK(g_yields == y + 1);                           /* preemption pended */
    kc_switch();
    CHECK(k_mutex_lock(&m, 0) == K_OK);
    g_panic_jmp = &pj;
    int panicked = 0;
    if (setjmp(pj) == 0) k_task_exit(); else panicked = 1;
    CHECK(panicked);                                    /* exit holding mutex */
    port_irq_restore(0);

    g_current->sp = g_current->stack_base;
    panicked = 0;
    if (setjmp(pj) == 0) k_switch_context(); else panicked = 1;
    CHECK(panicked);                                    /* overflow detected */
    g_panic_jmp = NULL;
}

void test_sched(void)
{
    priorities_and_round_robin();
    delays_across_wrap();
    semaphores();
    pi_basic_and_errors();
    pi_chain(K_WAIT_FOREVER);
    pi_chain(7);
    pi_multiple_held_and_cycles();
    pi_owner_blocked_on_sem();
    unsigned before = inversion(false), after = inversion(true);
    printf("  inversion: semaphore wait=%u ticks, PI mutex wait=%u ticks\n", before, after);
    CHECK(before == 58);        /* 50 of M + the 8 left in L's section */
    CHECK(after == 8);          /* just the rest of L's section */
    lifecycle_and_guards();
    public_wrappers();
}
