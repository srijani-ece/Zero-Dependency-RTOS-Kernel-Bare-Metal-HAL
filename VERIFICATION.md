# Verification report

Run on 28 Dec 2026, Ubuntu 24.04 container. `arm-none-eabi-gcc` 13.2.1,
host `gcc` 13.3.0, `clang` 18.1.3, QEMU 8.2.2. **No physical hardware.**

## Executed

| Command | Result |
|---|---|
| `make m3`, `make m0plus` with `-Werror -pedantic -Wconversion` and more | pass, no warnings |
| Same with `OPT='-O2 -fanalyzer'` | pass, no findings |
| `make host-test HOSTCC=gcc` (ASan+UBSan) | pass, 0 failed checks |
| `make host-test HOSTCC=clang` | pass, 0 failed checks |
| `make tsan` with gcc and clang | pass, no races reported |
| `make qemu-test` at `-O0`, `-O2`, `-Os`, `-O3` | 6/6 scenarios pass at each |

QEMU scenarios, each on the M3 and M0+ images: boot self-tests, shell commands
and overlong line, injected stack overflow, injected HardFault.

Boot output at `-O2`:

```
selftest crc32: PASS
selftest frame+pool: PASS
selftest context registers: PASS
inversion: semaphore_wait=58 mutex_wait=8 ticks
priority inheritance: PASS
```

Host scheduler stress: 40 fixed seeds, 200,000 operations, invariants re-checked
after every operation, including an independent brute-force computation of
inherited priority.

## Do the tests catch bugs?

Each defect below was introduced on purpose, detected, then reverted.

| Injected defect | Caught by |
|---|---|
| No de-boost on mutex timeout | host |
| No transitive inheritance | host |
| Only the newest held mutex counted | host |
| Boost does not re-sort a semaphore queue | host |
| No deadlock cycle check | host |
| Tick comparison not wrap-safe | host |
| Pool accepts double free | host |
| Ring full test off by one | host |
| Frame length limit off by one | host |
| Ring publish without release ordering | TSan |
| Pool alloc without lock | TSan |
| M3 PendSV does not restore R11 | QEMU register self-test |
| M0+ PendSV swaps R8 and R9 | QEMU register self-test |

The host rows were run with gcc. This shows the tests can fail; it does not show
the absence of other defects.

## Bugs found and fixed while building this

1. `kernel/sched.h` shadowed the system `<sched.h>` used by `pthread.h`, so the
   host build failed. Renamed to `kcore.h`.
2. The pool did not notice a free-list link overwritten with `NULL` or with the
   block's own address. Found in review; tests added.
3. The UART driver could, in principle, have its handler pointers stored after
   the IRQ was enabled. Found in review; compiler barrier added. No test can
   demonstrate this one.
4. A host test formed an out-of-bounds pointer. Clang's UBSan reported it; the
   gcc run had not. Test fixed.

## Line coverage (host, gcov)

| File | Lines |
|---|---|
| `sync.c`, `pool.c`, `ringbuf.c`, `crc32.c` | 100% |
| `sched.c` | 99% |
| `frame.c` | 95% |
| `shell.c` | 85% |
| `fmt.c` | 83% |
| `kernel.c` | 76% (rest partly exercised in QEMU, not measured) |
| `watchdog.c` | 0% (empty hooks) |

## Checked statically only, or not at all

- GitHub Actions workflow: passing on `main` (verified via CI; previously noted as YAML-only before remote execution).
- Main stack (MSP) overflow: not fault-injected in CI or QEMU runs.
- Real silicon: interrupt timing, clocks, UART line rate, faults.
- A true ARMv6-M core (the M0+ image ran on an emulated M3).
- UART hardware overrun, ring-full under load, NMI, unexpected-IRQ handler, and
  the HardFault guard against a wild stack pointer.
- Interrupt latency and worst-case stack depth: not measured.
- Long-duration soak on target.

## Remaining `ASSUMPTION` items

In `include/board_config.h` and the linker script: system clock, UART0 base,
RX IRQ number, UART register offsets and bits, FLASH/RAM regions. All agree with
the QEMU source; none has been checked against ARM's documents.

The core register addresses in `arch/cortex-m/cm_regs.h` are architectural.
SysTick, NVIC and PendSV behaved as expected in QEMU, but the file was not
compared line by line with the ARM Architecture Reference Manual.
