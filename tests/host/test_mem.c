#include <string.h>
#include "pool.h"
#include "ringbuf.h"
#include "test.h"

POOL_DEFINE(tp, 24, 40);

static void pool_basics(void)
{
    static _Alignas(8) uint8_t mem[64];
    static uint32_t map[1];
    pool_t p;
    CHECK(!pool_init(&p, mem, sizeof mem, map, 1, 16, 5));      /* too small */
    CHECK(!pool_init(&p, mem + 1, 32, map, 1, 16, 1));          /* unaligned */
    CHECK(!pool_init(&p, mem, sizeof mem, map, 0, 16, 1));      /* no bitmap */
    CHECK(!pool_init(&p, mem, sizeof mem, map, 1, 0, 1));
    CHECK(!pool_init(&p, mem, sizeof mem, map, 1, SIZE_MAX, 1));

    CHECK(POOL_INIT(tp, 24, 40));
    void *b[40];
    for (int i = 0; i < 40; i++) {
        b[i] = pool_alloc(&tp);
        CHECK(b[i] != NULL);
        CHECK((uintptr_t)b[i] % 8u == 0u);
        memset(b[i], 0xEE, 24);
        for (int j = 0; j < i; j++) CHECK(b[j] != b[i]);
    }
    CHECK(pool_alloc(&tp) == NULL);
    pool_stats_t s;
    pool_get_stats(&tp, &s);
    CHECK(s.in_use == 40 && s.peak == 40 && s.fails == 1);

    CHECK(!pool_free(&tp, NULL));
    CHECK(!pool_free(&tp, &s));                        /* foreign */
    CHECK(!pool_free(&tp, (uint8_t *)b[3] + 1));       /* interior */
    CHECK(pool_free(&tp, b[3]));
    CHECK(!pool_free(&tp, b[3]));                      /* double */
    pool_get_stats(&tp, &s);
    CHECK(s.bad_frees == 4 && s.in_use == 39 && s.frees == 1);
}

static void pool_use_after_free(void)
{
    static _Alignas(8) uint8_t outside[32];
    for (int kind = 0; kind < 4; kind++) {
        CHECK(POOL_INIT(tp, 24, 40));
        void *a = pool_alloc(&tp);
        void *c = pool_alloc(&tp);
        CHECK(pool_free(&tp, a));               /* a is free-list head */
        void *bad = (kind == 0) ? NULL : (kind == 1) ? (void *)outside
                    : (kind == 2) ? a : c;      /* c is allocated */
        memcpy(a, &bad, sizeof bad);            /* write after free */
        CHECK(pool_alloc(&tp) == NULL);
        pool_stats_t s;
        pool_get_stats(&tp, &s);
        CHECK(s.corrupt == 1);
    }
}

static void pool_random(void)
{
    CHECK(POOL_INIT(tp, 24, 40));
    uint8_t *live[40] = { 0 };
    uint32_t rng = 7, n = 0, peak = 0;
    for (int it = 0; it < 100000; it++) {
        uint32_t i = prng(&rng) % 40u;
        if (live[i] == NULL) {
            live[i] = pool_alloc(&tp);
            CHECK(live[i] != NULL);
            memset(live[i], (int)i, 24);
            if (++n > peak) peak = n;
        } else {
            for (int k = 0; k < 24; k++) CHECK(live[i][k] == i);  /* no overlap */
            CHECK(pool_free(&tp, live[i]));
            live[i] = NULL;
            n--;
        }
    }
    pool_stats_t s;
    pool_get_stats(&tp, &s);
    CHECK(s.in_use == n && s.peak == peak && s.corrupt == 0 && s.bad_frees == 0);
}

static void ring(void)
{
    static uint8_t mem[8];
    ringbuf_t rb;
    uint8_t v;
    CHECK(!rb_init(&rb, mem, 0));
    CHECK(!rb_init(&rb, mem, 6));
    CHECK(rb_init(&rb, mem, 8));
    CHECK(!rb_pop(&rb, &v));
    rb.head = rb.tail = UINT32_MAX - 3u;        /* cross the counter wrap */
    for (int round = 0; round < 5; round++) {
        for (int i = 0; i < 8; i++) CHECK(rb_push(&rb, (uint8_t)(round * 8 + i)));
        CHECK(!rb_push(&rb, 0xFF));
        for (int i = 0; i < 8; i++) CHECK(rb_pop(&rb, &v) && v == round * 8 + i);
        CHECK(!rb_pop(&rb, &v));
    }
    CHECK(rb_dropped(&rb) == 5);
}

void test_mem(void)
{
    pool_basics();
    pool_use_after_free();
    pool_random();
    ring();
}
