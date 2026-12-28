/*
 * Lock-free single-producer / single-consumer byte ring.
 * Exactly ONE context may push (e.g. the RX ISR) and ONE may pop (one task).
 */
#ifndef RINGBUF_H
#define RINGBUF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t *buf;
    uint32_t mask;
    uint32_t head;      /* free-running; written by producer only */
    uint32_t tail;      /* free-running; written by consumer only */
    uint32_t dropped;   /* written by producer only */
} ringbuf_t;

bool rb_init(ringbuf_t *rb, uint8_t *storage, uint32_t size_pow2);
bool rb_push(ringbuf_t *rb, uint8_t byte);      /* producer */
bool rb_pop(ringbuf_t *rb, uint8_t *byte);      /* consumer */
uint32_t rb_dropped(const ringbuf_t *rb);       /* any context */

#endif
