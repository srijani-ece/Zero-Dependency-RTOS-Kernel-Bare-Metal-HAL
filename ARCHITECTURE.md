# Architecture

This document describes what the code does. Where something is untested or
assumed, it says so.

## 1. System context

This repository is the kernel and runtime only. These are separate companion
repositories, with no build or source dependency in either direction:

| Companion | Role | Likely integration point (not implemented) |
|---|---|---|
| STM32C0 bootloader | Loads and validates an application image | Application linker origin and vector table relocation |
| [UDS ISO 14229 simulator](https://github.com/srijani-ece/uds-protocol-simulator) | ECU state machine and security handshake | A task fed by a transport; ISO-TP is not provided here |
| [Standalone SPSC benchmark](https://github.com/srijani-ece/spsc-lock-free-queue) | Ring buffer performance study | None. `drivers/ringbuf.c` is written independently |
ARMv6-M (M0+) build/ABI coverage is verified alongside the QEMU `mps2-an385` (Cortex-M3) runtime, but it is not a substitute for real STM32C0 silicon bring-up (linker script, clock tree, UART driver, vector table).

### Module boundaries

```
 app/main.c         demo and boot self-tests
   |
 shell/             CLI; output through a callback, no UART knowledge
   |
 kernel/kernel.c    public API: context checks + critical sections
 kernel/sched.c     portable: ready queues, timers, tick      <- host tested
 kernel/sync.c      portable: semaphore, PI mutex             <- host tested
 mm/  util/         pool, CRC, framing, formatting            <- host tested
 drivers/ringbuf.c  portable SPSC                             <- host tested
   |
 kernel/port.h      the only interface the portable code needs
   |
 arch/cortex-m/     PendSV, SVC, SysTick, startup, linker     <- QEMU only
 drivers/uart_cmsdk.c, include/board_config.h                 <- board specific
 tests/host/port_host.c   mock port (IRQ lock = recursive pthread mutex)
```

`kernel/kcore.h` is private to the kernel and its tests. The shell reads task
data through `k_task_info()`, never through TCBs.

## 2. Scheduler

- Priorities 0..31, **higher number wins**. 0 is reserved for idle.
- One FIFO per priority plus a 32-bit bitmap; selection is `clz`, O(1).
- The running task is the head of the highest non-empty queue. A preempted task
  stays at the head. Equal priorities rotate every tick.
- Up to `K_MAX_TASKS` (16) registrations **including idle**. A dead task keeps
  its slot until the same TCB is reused.
- TCBs and stacks are caller-provided static storage.
- Timers: a list sorted by time remaining, compared by unsigned difference, so
  tick wrap is safe. Finite timeouts are clamped to 2^31-1 ticks.
- `k_delay(n)` wakes on the n-th tick interrupt, so real time is between n-1 and
  n tick periods.

```
            create                       give / unlock / timeout / delay done
   (none) ---------> READY <-------------------------------------+
                      |  |---- k_delay ------> SLEEPING ---------+
                      |  |---- sem_take -----> BLOCKED_SEM ------+
                      |  |---- mutex_lock ---> BLOCKED_MUTEX ----+
                      +-- return from entry --> DEAD
```

## 3. Synchronisation and priority inheritance

- Wait queues are ordered by effective priority, FIFO among equals.
- Release is a **direct handoff** to the top waiter, so nobody can barge in.
- Mutex: non-recursive, owner-only unlock, task context only.
- `effective = max(base, top waiter of every mutex still held)`. This is
  recomputed on block, unlock and **timeout**, and follows chains
  (owner blocked on another mutex), bounded by `K_MAX_TASKS`.
- A lock that would close a mutex wait-for cycle returns `K_ERR_DEADLOCK`.
  Cycles that pass through a semaphore are **not** detected.
- Semaphores never inherit. That is what the "before" run uses.

Inversion scenario (host test, tick-exact, and repeated on target):
L locks and needs 10 ticks; H wants the lock at t=2; M needs 50 ticks from t=4.

```
semaphore   L ##..  M preempts L: ##################################  L ########  H gets it
            H waits 58 ticks  (all of M's 50 ticks, plus L's remaining 8)

PI mutex    L ##########  (runs at H's priority from t=2)  H gets it   M runs afterwards
            H waits 8 ticks
```

## 4. Context switching

### Stacks and priorities

| Stack | Used by |
|---|---|
| MSP | `Reset_Handler`/`main` before start, then all exception handlers |
| PSP | every task, including idle |

| Exception | Priority | Note |
|---|---|---|
| SVC | 0 (reset value) | used once, to start the first task |
| UART0 RX | 0x80 | may preempt SysTick and PendSV |
| SysTick, PendSV | 0xFF | lowest; they never preempt each other |
*NVIC ordering: lower numeric value = higher priority (so `UART0 RX` at `0x80` can preempt `SysTick`/`PendSV` at `0xFF`, while `SysTick` and `PendSV` share priority and do not preempt each other).*

### Saved frame of a parked task

```
 higher address   <- stack top, 8-byte aligned
   [15] xPSR  \
   [14] PC     |
   [13] LR     |  pushed by hardware on exception entry
   [12] R12    |  (after padding SP to 8 bytes if CCR.STKALIGN requires;
   [11] R3     |   stacked xPSR bit 9 records the padding)
   [10] R2     |
   [ 9] R1     |
   [ 8] R0    /
   [ 7] R11   \
   [ 6] R10    |
   [ 5] R9     |  pushed by PendSV
   [ 4] R8     |
   [ 3] R7     |
   [ 2] R6     |
   [ 1] R5     |
   [ 0] R4    /   <- tcb->sp
 ...              free stack (filled with 0xA5A5A5A5)
   4 words        canary 0xC0DEFACE
 lower address    <- stack base, 8-byte aligned
```

A new task gets the same frame, with `R0 = arg`, `PC = entry` (bit 0 clear),
`LR = k_task_exit` and `xPSR = 0x01000000` (Thumb). After the hardware unstacks
it, SP equals the aligned stack top, which satisfies AAPCS at function entry.

### MSP during PendSV

```
   LR (EXC_RETURN = 0xFFFFFFFD)
   R3 (&g_current)              <- 8 bytes, keeps MSP aligned for the C call
```

PendSV is the lowest priority, so it always interrupts thread mode: the hardware
frame is on PSP and `EXC_RETURN` is `0xFFFFFFFD` (thread mode, PSP, no FPU).

### Sequences

**PendSV:** read PSP, push `R4–R11` below it, store it in `g_current->sp`, execute `cpsid i` (unconditional mask, **not** `mrs`/`msr` save-restore of prior `PRIMASK`), call `k_switch_context` (stack check, then pick), execute `cpsie i` (unconditionally re-enables IRQs rather than restoring caller state), load the new `sp`, pop `R4–R11`, write PSP, `bx lr`.

**Start**: `k_start` queues idle, picks a task, sets PendSV/SysTick priority, resets
MSP to `_estack`, `svc 0`. The SVC handler marks the kernel started and enables
SysTick (it cannot be preempted by either), then loads the first frame onto PSP
and returns with `0xFFFFFFFD`.

**ARMv6-M (M0+)** has no `STMDB` and cannot store high registers with `STM`, so
R8-R11 are copied through R4-R7. The frame layout is identical.

## 5. Memory map

QEMU `mps2-an385`. The model offers 4 MiB at each address; the linker script
deliberately uses less. `ASSUMPTION: verify against RM/DS`.

```
0x00000000  FLASH 256K   vectors, .text, .rodata, .data load image
0x20000000  RAM    64K   .data | .bss (task stacks, pool, TCBs) | free
0x2000F800               main stack (MSP), 2K, grows down, NOT checked
0x20010000  _estack
0x40004000  CMSDK UART0
0xE000E000  System Control Space (architectural)
```

Measured at `-O2`: about 9 KB of flash (M3), 9.8 KB (M0+), 5.8 KB of `.bss`
including the demo's task stacks, plus the 2 KB main stack. The linker fails the
build if `.bss` reaches the main stack.

Note: M0+ cross-build/ABI checks do not substitute for STM32C0 linker script, clock tree, vector table, or UART bring-up.

## 6. Concurrency and IRQ rules

Critical sections use `PRIMASK`, which exists on both architectures. It masks
every configurable-priority interrupt, so any such ISR may call the ISR-safe
functions. NMI and HardFault handlers must not.

| Function | Task | ISR | Before `k_start` |
|---|---|---|---|
| `k_task_create` | yes | no | yes |
| `k_delay` | yes | no | no |
| `k_sem_take`, timeout 0 | yes | yes | yes |
| `k_sem_take`, timeout > 0 | yes | no | no |
| `k_sem_give` | yes | yes | yes |
| `k_mutex_lock` / `unlock` | yes | no | no |
| `pool_alloc` / `pool_free` | yes | yes | yes |
| `rb_push` / `rb_pop` | one producer, one consumer | same | yes |

Rules:

1. Misuse returns `K_ERR_CONTEXT`, including blocking with interrupts masked.
2. The UART RX ring has one producer (the ISR) and one consumer (the shell).
3. `uart_putc` is not reentrant. The demo and shell are sequenced by a
   semaphore; add a mutex before letting two tasks print concurrently.
4. Do not re-initialise a semaphore or mutex that has waiters or an owner.
5. Critical-section length is bounded but not constant: queue inserts and
   inheritance scale with task count, and `k_task_create` paints the whole stack
   with interrupts masked. Create large tasks at boot.
6. UART RX clears the interrupt **before** draining the data register, so a byte
   arriving mid-drain raises it again.

## 7. Runtime modules

**Pool.** Free list inside free blocks plus an allocation bitmap. `alloc` and
`free` are O(1); `init` is O(n). No external fragmentation. Rejects foreign,
interior and double frees, and refuses to follow a damaged link. It cannot
detect a stale pointer freed after the block was handed out again.

**Ring.** Power-of-two size, free-running indices, acquire/release publication.
When full, the new byte is dropped and counted.

**Framing.** `A5 5A | len(u16 LE) | payload | crc32(u32 LE)`, CRC over length and
payload, payload at most 128 bytes. A length above the limit is rejected before
any payload is stored. **Limitation:** the decoder does not rescan bytes of a
rejected frame, so a corrupted length that is still in range can swallow the
next frames. Call `frame_decoder_reset()` on an inter-byte timeout. CRC-32
detects corruption; it gives no authenticity.

**Shell.** 47 characters per line. A longer line is discarded whole and never
executed in truncated form.

**Watchdog.** `wdt_init` and `wdt_kick` are weak no-ops; no registers are
programmed. Idle kicks, so a task that hogs the CPU will starve the watchdog.

## 8. Failure modes

| Failure | Detection | Response | Gap |
|---|---|---|---|
| Stack overflow | canary and SP range at each switch out | panic | After the fact; neighbouring RAM may already be damaged. No MPU |
| Main stack overflow | none | undefined | Not checked | (MSP overflow is not fault-injected in CI; treat `Main stack overflow` as unverified in automated runs).
| Illegal instruction, bus fault | HardFault | report PC, LR, CFSR, HFSR | M0+ has no CFSR/HFSR |
| Unexpected IRQ | `Default_Handler` | panic | |
| Task exits holding a mutex | `k_task_exit` | panic | |
| Mutex deadlock | cycle check at lock | error to caller | Semaphore cycles |
| Pool exhaustion | `NULL` + `fails` counter | caller decides | |
| RX overflow | ring `dropped`, UART overrun count | byte lost | Overrun count is not shown in the shell |
| Panic | `fault_report` | print, call `fault_hook`, spin | No reset unless the hook does one |

## 9. Build, test, run

```sh
make                        # build/cortex-m3/kernel.elf
make m0plus                 # build/cortex-m0plus/kernel.elf
make INJECT=1               # stack overflow demo (INJECT=2: HardFault)
make host-test              # ASan + UBSan   (HOSTCC=clang for clang)
make tsan                   # ThreadSanitizer (HOSTCC=clang for clang)
make qemu-test              # boot, shell and fault injection, M3 and M0+
make check                  # all of the above tests
make qemu                   # interactive
```

The QEMU command behind `make qemu`:

```sh
qemu-system-arm -M mps2-an385 -cpu cortex-m3 \
    -kernel build/cortex-m3/kernel.elf -nographic -icount shift=5
```

The M0+ image runs on the same Cortex-M3 machine. That exercises the ARMv6-M
instruction sequences, **not** an ARMv6-M core.

Changing `OPT` or other flags does not trigger a rebuild: run `make clean`.

## 10. Troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| `arm-none-eabi-gcc: not found` | toolchain missing | install `gcc-arm-none-eabi` |
| Cannot find `libclang_rt.asan` | clang runtime missing | install `libclang-rt-18-dev` (match your clang) |
| TSan: `unexpected memory mapping` | ASLR entropy | `sudo sysctl vm.mmap_rnd_bits=28` |
| QEMU shows nothing | wrong machine or serial not on stdio | use the command above |
| Cannot quit QEMU | `-nographic` captures Ctrl-C | Ctrl-A, then X |
| Immediate HardFault after a port | vector table, RAM size or missing Thumb bit | `arm-none-eabi-addr2line -e kernel.elf <pc>` |
| `PANIC: stack overflow` | stack too small | enlarge it; check `tasks` for `stack_free` |
| `RAM overflow` at link | `.bss` too big | shrink stacks or pool |
| `K_ERR_CONTEXT` | blocking from ISR, before start, or IRQs masked | see section 6 |

## 11. Porting and assumptions

Every board number is in `include/board_config.h`; the linker script holds the
memory sizes. The values match the QEMU 8.2.2 source but have **not** been
checked against ARM's application note or TRM:

`BOARD_SYSCLK_HZ`, `BOARD_UART0_BASE`, `BOARD_UART0_RX_IRQ`, the `UART_REG_*`
offsets and bits, and the FLASH/RAM regions.

An STM32C0 port would need, at least: a new linker script, a UART driver, clock
setup, a vector table matching the part, and a check of the RAM budget in
section 5 against the datasheet. None of that is done.

No FPU context is saved. Do not build for a core with `-mfloat-abi=hard`.
