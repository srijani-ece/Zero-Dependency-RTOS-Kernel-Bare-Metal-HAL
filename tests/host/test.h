#ifndef TEST_H
#define TEST_H

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include "kernel.h"

extern unsigned long g_checks, g_fails;

#define CHECK(c) do { g_checks++; if (!(c)) { g_fails++; \
    printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
    if (g_fails > 20) exit(1); } } while (0)

/* deterministic PRNG so failures reproduce */
static inline uint32_t prng(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return *s = x;
}

/* host port controls */
extern unsigned g_yields;
extern bool g_in_isr;
extern jmp_buf g_start_jmp;
extern jmp_buf *g_panic_jmp;

void test_mem(void);
void test_util(void);
void test_sched(void);
void test_stress(void);

#endif
