#include "ringbuf.h"

bool rb_init(ringbuf_t *rb, uint8_t *storage, uint32_t size_pow2)
{
    if ((rb == NULL) || (storage == NULL) || (size_pow2 == 0u) ||
        ((size_pow2 & (size_pow2 - 1u)) != 0u) || (size_pow2 > 0x80000000u)) {
        return false;
    }
    rb->buf = storage;
    rb->mask = size_pow2 - 1u;
    rb->head = 0;
    rb->tail = 0;
    rb->dropped = 0;
    return true;
}

bool rb_push(ringbuf_t *rb, uint8_t byte)
{
    uint32_t head = __atomic_load_n(&rb->head, __ATOMIC_RELAXED);
    uint32_t tail = __atomic_load_n(&rb->tail, __ATOMIC_ACQUIRE);

    if ((head - tail) > rb->mask) {             /* full */
        uint32_t d = __atomic_load_n(&rb->dropped, __ATOMIC_RELAXED);
        __atomic_store_n(&rb->dropped, d + 1u, __ATOMIC_RELAXED);
        return false;
    }
    rb->buf[head & rb->mask] = byte;
    __atomic_store_n(&rb->head, head + 1u, __ATOMIC_RELEASE);  /* publish */
    return true;
}

bool rb_pop(ringbuf_t *rb, uint8_t *byte)
{
    uint32_t tail = __atomic_load_n(&rb->tail, __ATOMIC_RELAXED);
    uint32_t head = __atomic_load_n(&rb->head, __ATOMIC_ACQUIRE);

    if (head == tail) {
        return false;
    }
    *byte = rb->buf[tail & rb->mask];
    __atomic_store_n(&rb->tail, tail + 1u, __ATOMIC_RELEASE);  /* free slot */
    return true;
}

uint32_t rb_dropped(const ringbuf_t *rb)
{
    return __atomic_load_n(&rb->dropped, __ATOMIC_RELAXED);
}
