/*
 * Initial task frame. Pure C, so the host tests check the exact layout.
 *
 *   offset from t->sp (words)          saved by
 *   [0..7]   R4 R5 R6 R7 R8 R9 R10 R11    software (PendSV)
 *   [8..11]  R0 R1 R2 R3                  hardware
 *   [12]     R12                          hardware
 *   [13]     LR                           hardware
 *   [14]     PC                           hardware
 *   [15]     xPSR                         hardware
 *   sp + 16 words == stack top (8-byte aligned)
 */
#ifndef STACK_FRAME_H
#define STACK_FRAME_H

#include <stddef.h>
#include <stdint.h>

#define FRAME_WORDS      16u
#define FRAME_IDX_R4     0u
#define FRAME_IDX_R0     8u
#define FRAME_IDX_R12    12u
#define FRAME_IDX_LR     13u
#define FRAME_IDX_PC     14u
#define FRAME_IDX_XPSR   15u
#define XPSR_THUMB       0x01000000u

/* words must be even and the stack base 8-byte aligned. */
static inline uint32_t *stack_frame_init(uint32_t *stack, size_t words,
                                         uint32_t pc, uint32_t arg, uint32_t lr)
{
    uint32_t *sp = stack + words - FRAME_WORDS;
    for (size_t i = 0; i < FRAME_WORDS; i++) {
        sp[i] = 0u;
    }
    sp[FRAME_IDX_R0] = arg;
    sp[FRAME_IDX_LR] = lr;                 /* keeps its Thumb bit */
    sp[FRAME_IDX_PC] = pc & ~1u;           /* stacked PC must be halfword */
    sp[FRAME_IDX_XPSR] = XPSR_THUMB;
    return sp;
}

#endif
