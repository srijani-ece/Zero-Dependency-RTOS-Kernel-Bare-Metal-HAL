/* Public kernel API. Higher number = higher priority. */
#ifndef K_KERNEL_H
#define K_KERNEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define K_PRIO_LEVELS        32u
#define K_PRIO_IDLE          0u            /* reserved for the idle task */
#define K_MAX_TASKS          16u
#define K_WAIT_FOREVER       UINT32_MAX
#define K_TIMEOUT_MAX        0x7FFFFFFFu   /* longer finite timeouts are clamped */
#define K_STACK_MIN_WORDS    64u
#define K_STACK_CANARY_WORDS 4u
#define K_STACK_FILL         0xA5A5A5A5u
#define K_STACK_CANARY       0xC0DEFACEu

typedef enum {
    K_OK = 0,
    K_PENDING = 1,          /* internal: caller was queued and must switch */
    K_ERR_TIMEOUT = -1,
    K_ERR_PARAM = -2,
    K_ERR_NOT_OWNER = -3,
    K_ERR_DEADLOCK = -4,
    K_ERR_OVERFLOW = -5,
    K_ERR_CONTEXT = -6
} k_status_t;

typedef enum {
    K_TASK_READY = 1,       /* includes the running task */
    K_TASK_SLEEPING,
    K_TASK_BLOCKED_SEM,
    K_TASK_BLOCKED_MUTEX,
    K_TASK_DEAD
} k_state_t;

typedef struct k_tcb k_tcb_t;
typedef struct k_sem k_sem_t;
typedef struct k_mutex k_mutex_t;
typedef void (*k_task_fn)(void *arg);

typedef struct {
    k_tcb_t *head;
    k_tcb_t *tail;
} k_list_t;

struct k_tcb {
    uint32_t *sp;                 /* MUST stay first: used by PendSV/SVC */
    uint32_t *stack_base;
    size_t stack_words;
    const char *name;
    k_state_t state;
    uint8_t base_prio;
    uint8_t eff_prio;             /* base_prio, or an inherited higher one */
    bool in_timer;
    volatile k_status_t wake_result;
    uint32_t wake_tick;
    volatile uint32_t run_ticks;  /* ticks that landed while running */
    k_tcb_t *q_next, *q_prev;     /* ready list OR one wait list */
    k_tcb_t *t_next, *t_prev;     /* timer list */
    k_sem_t *wait_sem;
    k_mutex_t *wait_mutex;
    k_mutex_t *held;              /* mutexes this task owns */
};

struct k_sem {
    k_list_t waiters;             /* priority order, FIFO among equals */
    uint32_t count;
    uint32_t max;
};

struct k_mutex {
    k_list_t waiters;
    k_tcb_t *owner;
    k_mutex_t *next_held;
};

typedef struct {
    const char *name;
    k_state_t state;
    uint8_t base_prio;
    uint8_t eff_prio;
    uint32_t run_ticks;
    size_t stack_words;
    size_t stack_free_words;      /* never-touched words (high-water mark) */
} k_task_info_t;

void k_init(void);
k_status_t k_task_create(k_tcb_t *tcb, const char *name, k_task_fn entry, void *arg,
                         unsigned prio, uint32_t *stack, size_t stack_words);
void k_start(void) __attribute__((noreturn));
void k_task_exit(void) __attribute__((noreturn));

k_tcb_t *k_current(void);
uint32_t k_ticks(void);
uint32_t k_switch_count(void);
bool k_task_info(size_t index, k_task_info_t *out);

k_status_t k_delay(uint32_t ticks);
void k_yield(void);

k_status_t k_sem_init(k_sem_t *s, uint32_t initial, uint32_t max);
k_status_t k_sem_take(k_sem_t *s, uint32_t timeout);
k_status_t k_sem_give(k_sem_t *s);                  /* ISR-safe */

void k_mutex_init(k_mutex_t *m);                    /* always priority-inheriting */
k_status_t k_mutex_lock(k_mutex_t *m, uint32_t timeout);
k_status_t k_mutex_unlock(k_mutex_t *m);

#endif
