/*
 * Demo: boot self-tests, a before/after priority-inversion run, then the CLI.
 * Build with INJECT=1 (stack overflow) or INJECT=2 (HardFault) to test those.
 */
#include "crc32.h"
#include "fmt.h"
#include "frame.h"
#include "kernel.h"
#include "pool.h"
#include "regcheck.h"
#include "ringbuf.h"
#include "shell.h"
#include "uart.h"
#include "watchdog.h"

#define STACK(name, words) static uint32_t name[words] __attribute__((aligned(8)))
#define WORDS(a) (sizeof(a) / sizeof((a)[0]))

static k_tcb_t t_demo, t_shell, t_lo, t_mid, t_hi;
STACK(st_demo, 256);
STACK(st_shell, 256);
STACK(st_lo, 128);
STACK(st_mid, 128);
STACK(st_hi, 128);

static k_sem_t s_boot_done, s_rx_ready, s_done, s_lock_sem;
static k_mutex_t s_lock_mtx;
static bool s_use_mutex;
static volatile uint32_t s_hi_wait;

static ringbuf_t s_rx;
static uint8_t s_rx_mem[128];
POOL_DEFINE(s_pool, 64, 8);
static shell_t s_shell;

static void put(void *ctx, char c)
{
    (void)ctx;
    uart_putc(c);
}
static const fmt_out_t s_out = { put, NULL };

static void check(const char *what, bool ok)
{
    fmt_str(&s_out, what);
    fmt_str(&s_out, ok ? ": PASS\r\n" : ": FAIL\r\n");
}

/* Consume n ticks of THIS task's CPU time (time spent preempted not counted). */
static void busy_ticks(uint32_t n)
{
    uint32_t start = k_current()->run_ticks;
    while ((k_current()->run_ticks - start) < n) {
    }
}

static void lock(void)
{
    if (s_use_mutex) {
        (void)k_mutex_lock(&s_lock_mtx, K_WAIT_FOREVER);
    } else {
        (void)k_sem_take(&s_lock_sem, K_WAIT_FOREVER);
    }
}

static void unlock(void)
{
    if (s_use_mutex) {
        (void)k_mutex_unlock(&s_lock_mtx);
    } else {
        (void)k_sem_give(&s_lock_sem);
    }
}

static void low_task(void *arg)
{
    (void)arg;
    lock();
    busy_ticks(10);             /* critical section */
    unlock();
    (void)k_sem_give(&s_done);
}

static void mid_task(void *arg)
{
    (void)arg;
    (void)k_delay(4);
    busy_ticks(50);             /* unrelated CPU hog */
    (void)k_sem_give(&s_done);
}

static void high_task(void *arg)
{
    (void)arg;
    (void)k_delay(2);
    uint32_t t0 = k_ticks();
    lock();
    s_hi_wait = k_ticks() - t0;
    unlock();
    (void)k_sem_give(&s_done);
}

static uint32_t run_inversion(bool use_mutex)
{
    s_use_mutex = use_mutex;
    (void)k_sem_init(&s_lock_sem, 1, 1);
    k_mutex_init(&s_lock_mtx);
    (void)k_sem_init(&s_done, 0, 3);

    (void)k_task_create(&t_lo, "low", low_task, NULL, 3, st_lo, WORDS(st_lo));
    (void)k_task_create(&t_mid, "mid", mid_task, NULL, 4, st_mid, WORDS(st_mid));
    (void)k_task_create(&t_hi, "high", high_task, NULL, 5, st_hi, WORDS(st_hi));
    for (int i = 0; i < 3; i++) {
        (void)k_sem_take(&s_done, K_WAIT_FOREVER);
    }
    (void)k_delay(2);           /* let the last one finish exiting */
    return s_hi_wait;
}

static void selftests(void)
{
    check("selftest crc32", crc32("123456789", 9) == 0xCBF43926u);

    static frame_decoder_t dec;
    uint8_t *buf = pool_alloc(&s_pool);
    bool ok = (buf != NULL);
    if (ok) {
        static const uint8_t msg[] = { 'p', 'i', 'n', 'g' };
        size_t n = frame_encode(buf, s_pool.st.block_size, msg, sizeof msg);
        frame_result_t r = FRAME_NEED_MORE;
        frame_decoder_reset(&dec);
        for (size_t i = 0; i < n; i++) {
            r = frame_decoder_push(&dec, buf[i]);
        }
        ok = (r == FRAME_OK) && (dec.len == sizeof msg);
        ok = pool_free(&s_pool, buf) && ok;
    }
    check("selftest frame+pool", ok);
}

static volatile uint32_t s_reg_bad;

static void reg_task(void *arg)
{
    s_reg_bad |= reg_check((uint32_t)(uintptr_t)arg, 400000u);
    (void)k_sem_give(&s_done);
}

/* Two equal-priority tasks, so every tick swaps them mid-check. */
static void context_switch_test(void)
{
    s_reg_bad = 0;
    (void)k_sem_init(&s_done, 0, 3);
    uint32_t before = k_switch_count();
    (void)k_task_create(&t_lo, "reg-a", reg_task, (void *)0x11110000u, 3,
                        st_lo, WORDS(st_lo));
    (void)k_task_create(&t_mid, "reg-b", reg_task, (void *)0x22220000u, 3,
                        st_mid, WORDS(st_mid));
    (void)k_sem_take(&s_done, K_WAIT_FOREVER);
    (void)k_sem_take(&s_done, K_WAIT_FOREVER);
    (void)k_delay(2);
    check("selftest context registers",
          (s_reg_bad == 0u) && ((k_switch_count() - before) >= 10u));
}

static void demo_task(void *arg)
{
    (void)arg;
    selftests();
    context_switch_test();

    uint32_t without = run_inversion(false);
    uint32_t with = run_inversion(true);
    fmt_str(&s_out, "inversion: ");
    fmt_kv(&s_out, "semaphore_wait", without);
    fmt_kv(&s_out, "mutex_wait", with);
    fmt_str(&s_out, "ticks\r\n");
    check("priority inheritance", (without >= 50u) && (with <= 12u));

    (void)k_sem_give(&s_boot_done);
}                               /* returning exits the task */

static void shell_task(void *arg)
{
    (void)arg;
    (void)k_sem_take(&s_boot_done, K_WAIT_FOREVER);
    shell_init(&s_shell, s_out, &s_pool, &s_rx);
    uart_rx_start(&s_rx, &s_rx_ready);
    shell_prompt(&s_shell);
    for (;;) {
        uint8_t c;
        while (rb_pop(&s_rx, &c)) {
            shell_input(&s_shell, (char)c);
        }
        (void)k_sem_take(&s_rx_ready, K_WAIT_FOREVER);
    }
}

#if defined(INJECT) && (INJECT == 1)
static struct {
    uint32_t guard[256];                    /* absorbs the overflow */
    uint32_t stack[128];
} s_bad __attribute__((aligned(8)));
static k_tcb_t t_bad;

static __attribute__((noinline)) uint32_t recurse(uint32_t depth)
{
    volatile uint32_t pad[8];
    pad[0] = depth;
    if (depth > 0u) {
        return recurse(depth - 1u) + pad[0];
    }
    (void)k_delay(1);                       /* switch while deep */
    return pad[0];
}

static void bad_task(void *arg)
{
    (void)arg;
    (void)recurse(16);
}
#elif defined(INJECT) && (INJECT == 2)
static k_tcb_t t_bad;
STACK(st_bad, 128);

static void bad_task(void *arg)
{
    (void)arg;
    __asm__ volatile("udf #0");             /* undefined instruction */
}
#endif

int main(void)
{
    fmt_str(&s_out, "\r\ncortexm-rtos boot\r\n");
    wdt_init(1000);
    k_init();
    if (!rb_init(&s_rx, s_rx_mem, sizeof s_rx_mem) ||
        !POOL_INIT(s_pool, 64, 8) ||
        (k_sem_init(&s_boot_done, 0, 1) != K_OK) ||
        (k_sem_init(&s_rx_ready, 0, 1) != K_OK) ||
        (k_task_create(&t_demo, "demo", demo_task, NULL, 6,
                       st_demo, WORDS(st_demo)) != K_OK) ||
        (k_task_create(&t_shell, "shell", shell_task, NULL, 2,
                       st_shell, WORDS(st_shell)) != K_OK)) {
        check("init", false);
        return 1;
    }
#if defined(INJECT) && (INJECT == 1)
    (void)k_task_create(&t_bad, "bad", bad_task, NULL, 7, s_bad.stack, WORDS(s_bad.stack));
#elif defined(INJECT) && (INJECT == 2)
    (void)k_task_create(&t_bad, "bad", bad_task, NULL, 7, st_bad, WORDS(st_bad));
#endif
    k_start();
}
