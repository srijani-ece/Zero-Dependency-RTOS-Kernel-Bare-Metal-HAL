/*
 * board_config.h - the ONLY place for board-specific numbers.
 * Board: ARM MPS2 + AN385 FPGA image (Cortex-M3), as modelled by QEMU 8.2.2.
 *
 * "QEMU-checked" means the value matches QEMU v8.2.2 hw/arm/mps2.c or
 * hw/char/cmsdk-apb-uart.c. That is NOT the same as checking ARM's documents,
 * so each one still carries an ASSUMPTION tag for real hardware.
 */
#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#define BOARD_SYSCLK_HZ     25000000u   /* QEMU-checked. ASSUMPTION: verify against RM/DS */
#define BOARD_TICK_HZ       1000u       /* our choice */

#define BOARD_UART0_BASE    0x40004000u /* QEMU-checked. ASSUMPTION: verify against RM/DS */
#define BOARD_UART0_RX_IRQ  0u          /* QEMU-checked. ASSUMPTION: verify against RM/DS */
#define BOARD_UART_BAUD     115200u     /* QEMU ignores the real line rate */
#define BOARD_UART_IRQ_PRIO 0x80u       /* above PendSV/SysTick (0xFF) */

/*
 * CMSDK APB UART register offsets and bits.
 * QEMU-checked. ASSUMPTION: verify against RM/DS (Cortex-M System Design Kit TRM).
 */
#define UART_REG_DATA       0x00u
#define UART_REG_STATE      0x04u
#define UART_REG_CTRL       0x08u
#define UART_REG_INTCLEAR   0x0Cu
#define UART_REG_BAUDDIV    0x10u
#define UART_STATE_TXFULL   (1u << 0)
#define UART_STATE_RXFULL   (1u << 1)
#define UART_STATE_RXOVR    (1u << 3)
#define UART_CTRL_TXEN      (1u << 0)
#define UART_CTRL_RXEN      (1u << 1)
#define UART_CTRL_RXIE      (1u << 3)
#define UART_INT_RX         (1u << 1)

#endif
