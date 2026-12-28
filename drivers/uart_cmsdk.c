#include "uart.h"
#include "board_config.h"
#include "cm_regs.h"

#define UART_REG(off) REG32(BOARD_UART0_BASE + (off))

static ringbuf_t *s_rx;
static k_sem_t *s_ready;
static volatile uint32_t s_overruns;

void uart_init(void)
{
    UART_REG(UART_REG_BAUDDIV) = BOARD_SYSCLK_HZ / BOARD_UART_BAUD;
    UART_REG(UART_REG_CTRL) = UART_CTRL_TXEN;
}

void uart_rx_start(ringbuf_t *rx, k_sem_t *ready)
{
    s_rx = rx;
    s_ready = ready;
    __asm__ volatile("" ::: "memory");  /* publish before the IRQ can fire */
    nvic_set_priority(BOARD_UART0_RX_IRQ, BOARD_UART_IRQ_PRIO);
    nvic_enable(BOARD_UART0_RX_IRQ);
    UART_REG(UART_REG_CTRL) = UART_CTRL_TXEN | UART_CTRL_RXEN | UART_CTRL_RXIE;
}

void uart_putc(char c)
{
    while ((UART_REG(UART_REG_STATE) & UART_STATE_TXFULL) != 0u) {
    }
    UART_REG(UART_REG_DATA) = (uint8_t)c;
}

void uart_puts(const char *s)
{
    while (*s != '\0') {
        uart_putc(*s++);
    }
}

uint32_t uart_hw_overruns(void)
{
    return s_overruns;
}

void UART0RX_IRQHandler(void)
{
    /* Clear first, then drain: a byte arriving mid-drain re-raises the IRQ. */
    UART_REG(UART_REG_INTCLEAR) = UART_INT_RX;
    if ((UART_REG(UART_REG_STATE) & UART_STATE_RXOVR) != 0u) {
        UART_REG(UART_REG_STATE) = UART_STATE_RXOVR;    /* write 1 to clear */
        s_overruns++;
    }
    while ((UART_REG(UART_REG_STATE) & UART_STATE_RXFULL) != 0u) {
        (void)rb_push(s_rx, (uint8_t)UART_REG(UART_REG_DATA));
    }
    (void)k_sem_give(s_ready);  /* binary: "already signalled" is fine */
}
