#include "regcheck.h"

/*
 * Thumb-1 only, so one body serves ARMv6-M and ARMv7-M. It pushes an odd
 * number of words (9), so SP is 4 mod 8 while spinning: exceptions taken
 * here also exercise the STKALIGN padding path.
 * r0 = seed, r1 = loop count (> 0). r8+i and r12 are reached through r2/r3.
 */
__attribute__((naked)) uint32_t reg_check(uint32_t seed __attribute__((unused)),
                                          uint32_t loops __attribute__((unused)))
{
    __asm__ volatile(
        ".syntax unified\n\t"
        "push {r4-r7, lr}\n\t"
        "mov r4, r8\n\t"
        "mov r5, r9\n\t"
        "mov r6, r10\n\t"
        "mov r7, r11\n\t"
        "push {r4-r7}\n\t"
        /* r4..r7 = seed+1..4, r8..r12 = seed+5..9 */
        "adds r4, r0, #1\n\t"
        "adds r5, r0, #2\n\t"
        "adds r6, r0, #3\n\t"
        "adds r7, r0, #4\n\t"
        "adds r2, r0, #5\n\t"
        "mov r8, r2\n\t"
        "adds r2, #1\n\t"
        "mov r9, r2\n\t"
        "adds r2, #1\n\t"
        "mov r10, r2\n\t"
        "adds r2, #1\n\t"
        "mov r11, r2\n\t"
        "adds r2, #1\n\t"
        "mov r12, r2\n\t"
        "1: subs r1, #1\n\t"
        "bne 1b\n\t"
        /* verify: r2 walks the expected values */
        "adds r2, r0, #1\n\t"
        "cmp r4, r2\n\t bne 9f\n\t"
        "adds r2, #1\n\t cmp r5, r2\n\t bne 9f\n\t"
        "adds r2, #1\n\t cmp r6, r2\n\t bne 9f\n\t"
        "adds r2, #1\n\t cmp r7, r2\n\t bne 9f\n\t"
        "adds r2, #1\n\t cmp r8, r2\n\t bne 9f\n\t"
        "adds r2, #1\n\t cmp r9, r2\n\t bne 9f\n\t"
        "adds r2, #1\n\t cmp r10, r2\n\t bne 9f\n\t"
        "adds r2, #1\n\t cmp r11, r2\n\t bne 9f\n\t"
        "adds r2, #1\n\t cmp r12, r2\n\t bne 9f\n\t"
        "movs r0, #0\n\t"
        "b 8f\n\t"
        "9: movs r0, #1\n\t"
        "8: pop {r4-r7}\n\t"
        "mov r8, r4\n\t"
        "mov r9, r5\n\t"
        "mov r10, r6\n\t"
        "mov r11, r7\n\t"
        "pop {r4-r7, pc}\n\t");
}
