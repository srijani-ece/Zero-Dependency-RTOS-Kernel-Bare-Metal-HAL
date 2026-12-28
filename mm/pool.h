/* O(1) fixed-block allocator over caller-provided static storage. */
#ifndef POOL_H
#define POOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define POOL_ALIGN 8u
#define POOL_BLOCK_SIZE(sz) \
    ((((size_t)(sz) < sizeof(void *) ? sizeof(void *) : (size_t)(sz)) + \
      (POOL_ALIGN - 1u)) & ~(size_t)(POOL_ALIGN - 1u))
#define POOL_BITMAP_WORDS(n) (((size_t)(n) + 31u) / 32u)

/* Defines name, name_mem and name_map. Call POOL_INIT before use. */
#define POOL_DEFINE(name, sz, n)                                             \
    static _Alignas(POOL_ALIGN) uint8_t name##_mem[POOL_BLOCK_SIZE(sz) * (n)]; \
    static uint32_t name##_map[POOL_BITMAP_WORDS(n)];                        \
    static pool_t name
#define POOL_INIT(name, sz, n)                                               \
    pool_init(&name, name##_mem, sizeof name##_mem, name##_map,              \
              POOL_BITMAP_WORDS(n), (sz), (n))

typedef struct {
    size_t block_size;
    size_t count;
    uint32_t in_use;
    uint32_t peak;
    uint32_t allocs;
    uint32_t frees;
    uint32_t fails;       /* exhausted */
    uint32_t bad_frees;   /* foreign, misaligned or double free */
    uint32_t corrupt;     /* free-list link damaged (use after free) */
} pool_stats_t;

typedef struct {
    uint8_t *mem;
    uint32_t *map;        /* bit set = block is allocated */
    void *free_head;
    pool_stats_t st;
} pool_t;

/* O(count). Not safe to call while the pool is in use. */
bool pool_init(pool_t *p, void *mem, size_t mem_bytes, uint32_t *map,
               size_t map_words, size_t block_size, size_t count);
void *pool_alloc(pool_t *p);          /* O(1), ISR-safe, NULL if none */
bool pool_free(pool_t *p, void *blk); /* O(1), ISR-safe, false if rejected */
void pool_get_stats(const pool_t *p, pool_stats_t *out);

#endif
