#include "pool.h"
#include "port.h"

static void set_next(void *blk, void *next)
{
    __builtin_memcpy(blk, &next, sizeof next);   /* no aliasing violation */
}

static void *get_next(const void *blk)
{
    void *next;
    __builtin_memcpy(&next, blk, sizeof next);
    return next;
}

/* Index of blk, or count if it is not the start of a block in this pool. */
static size_t block_index(const pool_t *p, const void *blk)
{
    uintptr_t base = (uintptr_t)p->mem;
    uintptr_t a = (uintptr_t)blk;
    if ((a < base) || (a >= base + p->st.block_size * p->st.count) ||
        (((a - base) % p->st.block_size) != 0u)) {
        return p->st.count;
    }
    return (size_t)((a - base) / p->st.block_size);
}

static bool used(const pool_t *p, size_t i)
{
    return (p->map[i / 32u] & (1u << (i % 32u))) != 0u;
}

bool pool_init(pool_t *p, void *mem, size_t mem_bytes, uint32_t *map,
               size_t map_words, size_t block_size, size_t count)
{
    if ((p == NULL) || (mem == NULL) || (map == NULL) || (count == 0u) ||
        (block_size == 0u) || (block_size > SIZE_MAX - POOL_ALIGN) ||
        (((uintptr_t)mem % POOL_ALIGN) != 0u)) {
        return false;
    }
    size_t bs = POOL_BLOCK_SIZE(block_size);
    if ((count > mem_bytes / bs) || (map_words < POOL_BITMAP_WORDS(count))) {
        return false;
    }
    p->mem = mem;
    p->map = map;
    p->st = (pool_stats_t){ .block_size = bs, .count = count };
    for (size_t i = 0; i < POOL_BITMAP_WORDS(count); i++) {
        map[i] = 0;
    }
    p->free_head = NULL;
    for (size_t i = count; i > 0u; i--) {
        void *blk = p->mem + (i - 1u) * bs;
        set_next(blk, p->free_head);
        p->free_head = blk;
    }
    return true;
}

void *pool_alloc(pool_t *p)
{
    uint32_t key = port_irq_save();
    void *blk = p->free_head;
    if (blk == NULL) {
        p->st.fails++;
    } else {
        void *next = get_next(blk);
        /* NULL is only legal on the last free block. */
        bool bad = (next == NULL) ? (p->st.in_use + 1u != p->st.count)
                                  : (next == blk);
        if (!bad && (next != NULL)) {
            size_t n = block_index(p, next);
            bad = (n >= p->st.count) || used(p, n);
        }
        if (bad) {
            p->st.corrupt++;          /* refuse to follow a damaged link */
            p->st.fails++;
            blk = NULL;
        } else {
            size_t i = block_index(p, blk);
            p->free_head = next;
            p->map[i / 32u] |= (1u << (i % 32u));
            p->st.allocs++;
            p->st.in_use++;
            if (p->st.in_use > p->st.peak) {
                p->st.peak = p->st.in_use;
            }
        }
    }
    port_irq_restore(key);
    return blk;
}

bool pool_free(pool_t *p, void *blk)
{
    bool ok = false;
    uint32_t key = port_irq_save();
    size_t i = block_index(p, blk);
    if ((i < p->st.count) && used(p, i)) {
        p->map[i / 32u] &= ~(1u << (i % 32u));
        set_next(blk, p->free_head);
        p->free_head = blk;
        p->st.frees++;
        p->st.in_use--;
        ok = true;
    } else {
        p->st.bad_frees++;
    }
    port_irq_restore(key);
    return ok;
}

void pool_get_stats(const pool_t *p, pool_stats_t *out)
{
    uint32_t key = port_irq_save();
    *out = p->st;
    port_irq_restore(key);
}
