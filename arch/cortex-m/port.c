/*
 * Cortex-M port (ARMv7-M, plus an ARMv6-M variant). No FPU support.
 *
 * Stacks:  MSP = handlers (and main() before k_start). PSP = every task.
 * PendSV and SysTick run at the lowest priority, so PendSV never preempts
 * another handler and always returns to thread mode on PSP.
 *
 * On exception entry from a task, hardware pushes to PSP (high to low):
 *     xPSR, PC, LR, R12, R3, R2, R1, R0
 * With CCR.STKALIGN=1 it first pads SP to 8 bytes (noted in stacked xPSR
 * bit 9) and undoes that on return. PendSV then pushes R11..R4 below, so a
 * parked task's t->sp points at R4 (layout in stack_frame.h).
 *
 * EXC_RETURN 0xFFFFFFFD = return to thread mode, use PSP, basic frame.
 *
 * AAPCS: SP is 8-byte aligned at every public call. Task entry sees SP at
 * the aligned stack top. Handlers push register PAIRS on MSP before `bl`.
 */
#include "board_config.h"
#include "cm_regs.h"
#include "port.h"
#include "kcore.h"
#include "stack_frame.h"

extern uint32_t _estack;    /* linker: initial MSP */

uint32_t port_irq_save(void)
{
    uint32_t primask;
    __asm__ volatile("mrs %0, primask\n\t"
                     "cpsid i" : "=r"(primask) :: "memory");
    return primask;
}

void port_irq_restore(uint32_t key)
{
    /* isb: a pended PendSV is taken before the next instruction runs. */
    __asm__ volatile("msr primask, %0\n\t"
                     "isb" :: "r"(key) : "memory");
}

bool port_irq_was_masked(uint32_t key)
{
    return (key & 1u) != 0u;
}

bool port_in_isr(void)
{
    uint32_t ipsr;
    __asm__ volatile("mrs %0, ipsr" : "=r"(ipsr));
    return ipsr != 0u;
}

void port_yield(void)
{
    SCB_ICSR = ICSR_PENDSVSET;
    __asm__ volatile("dsb\n\tisb" ::: "memory");
}

void port_idle(void)
{
    __asm__ volatile("wfi" ::: "memory");
}

uint32_t *port_stack_init(uint32_t *stack, size_t words, k_task_fn entry, void *arg)
{
    return stack_frame_init(stack, words, (uint32_t)(uintptr_t)entry,
                            (uint32_t)(uintptr_t)arg,
                            (uint32_t)(uintptr_t)k_task_exit);
}

void port_tick_start(void)
{
    SYST_RVR = (BOARD_SYSCLK_HZ / BOARD_TICK_HZ) - 1u;
    SYST_CVR = 0u;
    SYST_CSR = SYST_CSR_CLKCPU | SYST_CSR_TICKINT | SYST_CSR_ENABLE;
}

void port_start(void)
{
    SCB_SHPR3 |= 0xFFFF0000u;       /* SysTick, PendSV = lowest priority */
    SCB_CCR |= CCR_STKALIGN;        /* RAO/WI on ARMv6-M */

    /* Reclaim the main stack (we never return), then enter the first task.
     * SVC keeps its reset priority 0, so nothing below can preempt it. */
    __asm__ volatile(
        "msr msp, %0\n\t"
        "cpsie i\n\t"
        "dsb\n\t"
        "isb\n\t"
        "svc 0\n\t"
        :: "r"((uint32_t)(uintptr_t)&_estack) : "memory");
    for (;;) {
    }
}

void SysTick_Handler(void);
void SysTick_Handler(void)
{
    k_tick_isr();
}

void SVC_Handler(void) __attribute__((naked));
void PendSV_Handler(void) __attribute__((naked));

/*
 * SVC: used once. MSP holds the SVC entry frame, which is simply abandoned.
 * PSP is not set yet, so we load it from the first task's saved frame.
 */
void SVC_Handler(void)
{
#if defined(__ARM_ARCH_6M__)
    __asm__ volatile(
        ".syntax unified\n\t"
        "push {r3, lr}\n\t"            /* MSP stays 8-byte aligned */
        "bl k_on_first_switch\n\t"
        "pop {r2, r3}\n\t"
        "ldr r1, =g_current\n\t"
        "ldr r1, [r1]\n\t"
        "ldr r0, [r1]\n\t"             /* r0 = t->sp -> [R4..R11][HW frame] */
        "adds r0, #16\n\t"
        "ldmia r0!, {r4-r7}\n\t"       /* values for r8-r11 */
        "mov r8, r4\n\t"
        "mov r9, r5\n\t"
        "mov r10, r6\n\t"
        "mov r11, r7\n\t"
        "msr psp, r0\n\t"              /* PSP -> hardware frame */
        "subs r0, #32\n\t"
        "ldmia r0!, {r4-r7}\n\t"
        "isb\n\t"
        "movs r0, #2\n\t"
        "mvns r0, r0\n\t"              /* 0xFFFFFFFD */
        "bx r0\n\t"
        ".ltorg\n\t");
#else
    __asm__ volatile(
        ".syntax unified\n\t"
        "push {r3, lr}\n\t"
        "bl k_on_first_switch\n\t"
        "pop {r3, lr}\n\t"
        "ldr r1, =g_current\n\t"
        "ldr r1, [r1]\n\t"
        "ldr r0, [r1]\n\t"             /* r0 = t->sp */
        "ldmia r0!, {r4-r11}\n\t"
        "msr psp, r0\n\t"              /* PSP -> hardware frame */
        "isb\n\t"
        "ldr lr, =0xFFFFFFFD\n\t"
        "bx lr\n\t"
        ".ltorg\n\t");
#endif
}

/*
 * PendSV: park the current task, pick the next one, resume it.
 * Only R4-R11 are handled here; hardware covers the rest.
 */
void PendSV_Handler(void)
{
#if defined(__ARM_ARCH_6M__)
    /* No STMDB and no high registers in STM: copy R8-R11 through R4-R7. */
    __asm__ volatile(
        ".syntax unified\n\t"
        "mrs r0, psp\n\t"
        "ldr r3, =g_current\n\t"
        "ldr r2, [r3]\n\t"
        "subs r0, #32\n\t"
        "str r0, [r2]\n\t"             /* t->sp */
        "stmia r0!, {r4-r7}\n\t"
        "mov r4, r8\n\t"
        "mov r5, r9\n\t"
        "mov r6, r10\n\t"
        "mov r7, r11\n\t"
        "stmia r0!, {r4-r7}\n\t"
        "push {r3, lr}\n\t"
        "cpsid i\n\t"
        "bl k_switch_context\n\t"
        "cpsie i\n\t"
        "pop {r2, r3}\n\t"             /* r2 = &g_current, r3 = EXC_RETURN */
        "ldr r1, [r2]\n\t"
        "ldr r0, [r1]\n\t"
        "adds r0, #16\n\t"
        "ldmia r0!, {r4-r7}\n\t"
        "mov r8, r4\n\t"
        "mov r9, r5\n\t"
        "mov r10, r6\n\t"
        "mov r11, r7\n\t"
        "msr psp, r0\n\t"
        "subs r0, #32\n\t"
        "ldmia r0!, {r4-r7}\n\t"
        "isb\n\t"
        "bx r3\n\t"
        ".ltorg\n\t");
#else
    __asm__ volatile(
        ".syntax unified\n\t"
        "mrs r0, psp\n\t"
        "isb\n\t"
        "ldr r3, =g_current\n\t"
        "ldr r2, [r3]\n\t"
        "stmdb r0!, {r4-r11}\n\t"
        "str r0, [r2]\n\t"             /* t->sp */
        "push {r3, lr}\n\t"            /* MSP: &g_current, EXC_RETURN */
        "cpsid i\n\t"                  /* SysTick/UART also touch the queues */
        "bl k_switch_context\n\t"
        "cpsie i\n\t"
        "pop {r3, lr}\n\t"
        "ldr r1, [r3]\n\t"             /* possibly a different task now */
        "ldr r0, [r1]\n\t"
        "ldmia r0!, {r4-r11}\n\t"
        "msr psp, r0\n\t"
        "isb\n\t"
        "bx lr\n\t"
        ".ltorg\n\t");
#endif
}
