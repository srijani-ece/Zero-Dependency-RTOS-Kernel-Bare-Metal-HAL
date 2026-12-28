/*
 * Architectural core registers (System Control Space). These addresses are
 * fixed by the ARMv6-M / ARMv7-M architecture, not by the board.
 * All accesses are 32-bit, which ARMv6-M requires for SHPRx and NVIC_IPRx.
 */
#ifndef CM_REGS_H
#define CM_REGS_H

#include <stdint.h>

#define REG32(addr)   (*(volatile uint32_t *)(uintptr_t)(addr))

#define SYST_CSR      REG32(0xE000E010u)
#define SYST_RVR      REG32(0xE000E014u)
#define SYST_CVR      REG32(0xE000E018u)
#define NVIC_ISER(n)  REG32(0xE000E100u + 4u * (n))
#define NVIC_IPR(n)   REG32(0xE000E400u + 4u * (n))
#define SCB_ICSR      REG32(0xE000ED04u)
#define SCB_CCR       REG32(0xE000ED14u)
#define SCB_SHPR3     REG32(0xE000ED20u)
#define SCB_CFSR      REG32(0xE000ED28u)   /* ARMv7-M only */
#define SCB_HFSR      REG32(0xE000ED2Cu)   /* ARMv7-M only */

#define ICSR_PENDSVSET   (1u << 28)
#define CCR_STKALIGN     (1u << 9)
#define SYST_CSR_ENABLE  (1u << 0)
#define SYST_CSR_TICKINT (1u << 1)
#define SYST_CSR_CLKCPU  (1u << 2)

static inline void nvic_enable(uint32_t irq)
{
    NVIC_ISER(irq / 32u) = 1u << (irq % 32u);
}

static inline void nvic_set_priority(uint32_t irq, uint32_t prio)
{
    uint32_t shift = 8u * (irq % 4u);
    uint32_t v = NVIC_IPR(irq / 4u) & ~(0xFFu << shift);
    NVIC_IPR(irq / 4u) = v | ((prio & 0xFFu) << shift);
}

#endif
