# cortexm-rtos

A small preemptive RTOS kernel for ARM Cortex-M, written from scratch: no vendor
HAL, no CMSIS drivers, no `malloc`. Verified on QEMU `mps2-an385` (Cortex-M3) with M0+ cross-build/ABI coverage; **not yet run on physical hardware** (including STM32C0).

- Priority scheduler with round-robin, tick/delay queue, hand-written PendSV/SVC
- Semaphores and priority-inheriting mutexes
- O(1) fixed-block pool, SPSC ring buffer, CRC-32 framing, UART shell
- Host tests under ASan, UBSan and TSan; QEMU smoke and fault-injection tests

```sh
sudo apt-get install gcc-arm-none-eabi qemu-system-arm clang libclang-rt-18-dev
make            # Cortex-M3 image
make qemu       # shell on UART0 (Ctrl-A then X to quit)
make check      # everything CI runs
```

Caveats: Stack overflows are detected at context switch, and a corrupted frame length can require reset/timeout to resync. See [ARCHITECTURE.md](ARCHITECTURE.md) and [VERIFICATION.md](VERIFICATION.md).
