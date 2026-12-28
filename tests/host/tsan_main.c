/* Real threads against the two concurrent modules. */
#include <pthread.h>
#include <sched.h>
#include <string.h>
#include "pool.h"
#include "ringbuf.h"
#include "test.h"

#define ITEMS 500000u
static ringbuf_t rb;
static uint8_t mem[64];

static void *producer(void *a)
{
    (void)a;
    for (uint32_t i = 0; i < ITEMS; ) {
        if (rb_push(&rb, (uint8_t)(i * 7u))) i++;
        else { (void)rb_dropped(&rb); sched_yield(); }
    }
    return NULL;
}

POOL_DEFINE(tp, 32, 16);
static unsigned long s_bad;

static void *churn(void *arg)
{
    uint8_t id = (uint8_t)(uintptr_t)arg;
    for (int i = 0; i < 100000; i++) {
        uint8_t *b = pool_alloc(&tp);
        if (b == NULL) continue;
        memset(b, id, 32);
        for (int k = 0; k < 32; k++)
            if (b[k] != id) __atomic_add_fetch(&s_bad, 1, __ATOMIC_RELAXED);
        if (!pool_free(&tp, b)) __atomic_add_fetch(&s_bad, 1, __ATOMIC_RELAXED);
    }
    return NULL;
}

int main(void)
{
    pthread_t p, c[4];
    CHECK(rb_init(&rb, mem, sizeof mem));
    CHECK(pthread_create(&p, NULL, producer, NULL) == 0);
    for (uint32_t i = 0; i < ITEMS; ) {
        uint8_t v;
        if (rb_pop(&rb, &v)) {
            if (v != (uint8_t)(i * 7u)) { CHECK(v == (uint8_t)(i * 7u)); break; }
            i++;
        } else {
            sched_yield();
        }
    }
    CHECK(pthread_join(p, NULL) == 0);

    CHECK(POOL_INIT(tp, 32, 16));
    for (int i = 0; i < 4; i++)
        CHECK(pthread_create(&c[i], NULL, churn, (void *)(uintptr_t)(i + 1)) == 0);
    for (int i = 0; i < 4; i++) CHECK(pthread_join(c[i], NULL) == 0);
    pool_stats_t s;
    pool_get_stats(&tp, &s);
    CHECK(s_bad == 0 && s.in_use == 0 && s.allocs == s.frees && s.corrupt == 0);

    printf("tsan: ring %u bytes in order, pool %u alloc/free, fails=%lu\n",
           ITEMS, s.allocs, g_fails);
    return (g_fails == 0u) ? 0 : 1;
}
