/* Vector table, C runtime init and CPU fault entry. */
#include <stddef.h>
#include <stdint.h>
#include "cm_regs.h"
#include "fault.h"
#include "kcore.h"
#include "uart.h"

extern uint32_t _estack, _sidata, _sdata, _edata, _sbss, _ebss;

int main(void);
void Reset_Handler(void);
void Default_Handler(void);
void NMI_Handler(void);
void HardFault_Handler(void) __attribute__((naked));
void SVC_Handler(void);
void PendSV_Handler(void);
void SysTick_Handler(void);
void k_fault_from_exception(const uint32_t *frame) __attribute__((used));

typedef void (*isr_t)(void);

struct vector_table {
    uint32_t *initial_msp;
    isr_t exc[15];          /* exception numbers 1..15 */
    isr_t irq[32];          /* AN385 has 32 external IRQs */
};

#define D  Default_Handler
#define D8 D, D, D, D, D, D, D, D

__attribute__((section(".isr_vector"), used))
static const struct vector_table g_vectors = {
    .initial_msp = &_estack,
    .exc = {
        Reset_Handler, NMI_Handler, HardFault_Handler,
        D, D, D,                /* MemManage, Bus, Usage: left disabled */
        0, 0, 0, 0,
        SVC_Handler, D, 0, PendSV_Handler, SysTick_Handler
    },
    .irq = {
        UART0RX_IRQHandler,     /* IRQ0 = BOARD_UART0_RX_IRQ */
        D, D, D, D, D, D, D,
        D8, D8, D8
    }
};

void Reset_Handler(void)
{
    uint32_t *src = &_sidata;
    for (uint32_t *dst = &_sdata; dst < &_edata; ) {
        *dst++ = *src++;
    }
    for (uint32_t *dst = &_sbss; dst < &_ebss; ) {
        *dst++ = 0u;
    }
    uart_init();            /* first, so early panics are visible */
    (void)main();
    k_panic("main returned", "boot");
}

void Default_Handler(void)
{
    k_panic("unexpected exception or IRQ", "?");
}

void NMI_Handler(void)
{
    k_panic("NMI", "?");
}

/* Pass whichever stack holds the exception frame (EXC_RETURN bit 2). */
void HardFault_Handler(void)
{
    __asm__ volatile(
        ".syntax unified\n\t"
        "movs r0, #4\n\t"
        "mov r1, lr\n\t"
        "tst r0, r1\n\t"
        "beq 1f\n\t"
        "mrs r0, psp\n\t"
        "b 2f\n\t"
        "1: mrs r0, msp\n\t"
        "2: ldr r2, =k_fault_from_exception\n\t"
        "bx r2\n\t"
        ".ltorg\n\t");
}

void k_fault_from_exception(const uint32_t *frame)
{
    fault_info_t info = { .reason = "HardFault", .task = "?" };

    /* Do not fault again while reading a wild stack pointer. */
    if (((uintptr_t)frame >= (uintptr_t)&_sdata) &&
        ((uintptr_t)(frame + 8) <= (uintptr_t)&_estack)) {
        info.lr = frame[5];
        info.pc = frame[6];
        info.xpsr = frame[7];
    }
#if !defined(__ARM_ARCH_6M__)
    info.cfsr = SCB_CFSR;
    info.hfsr = SCB_HFSR;
#endif
    if (g_current != NULL) {
        info.task = g_current->name;
    }
    fault_report(&info);
}
