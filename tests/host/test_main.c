#include "test.h"

int main(void)
{
    static const struct { const char *name; void (*fn)(void); } t[] = {
        { "mem", test_mem }, { "util", test_util },
        { "sched", test_sched }, { "stress", test_stress },
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
        unsigned long c = g_checks, f = g_fails;
        t[i].fn();
        printf("%-7s checks=%lu fails=%lu\n", t[i].name, g_checks - c, g_fails - f);
    }
    printf("TOTAL checks=%lu fails=%lu\n", g_checks, g_fails);
    return (g_fails == 0u) ? 0 : 1;
}
