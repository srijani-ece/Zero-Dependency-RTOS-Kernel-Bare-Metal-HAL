/* CMSDK APB UART0: polled TX (tasks/fault path), interrupt-driven RX. */
#ifndef UART_H
#define UART_H

#include "kernel.h"
#include "ringbuf.h"

void uart_init(void);
/* The ISR becomes the ring's only producer and gives `ready` after each burst. */
void uart_rx_start(ringbuf_t *rx, k_sem_t *ready);
void uart_putc(char c);                 /* busy-waits; not reentrant */
void uart_puts(const char *s);
uint32_t uart_hw_overruns(void);
void UART0RX_IRQHandler(void);

#endif
