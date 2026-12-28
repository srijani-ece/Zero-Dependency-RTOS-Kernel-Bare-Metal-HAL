# cortexm-rtos

A small preemptive RTOS kernel for ARM Cortex-M, written from scratch: no vendor
HAL, no CMSIS drivers, no `malloc`. Runs on QEMU `mps2-an385`. **Not yet run on
physical hardware.**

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

See [ARCHITECTURE.md](ARCHITECTURE.md) and [VERIFICATION.md](VERIFICATION.md).
