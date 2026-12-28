#!/usr/bin/env python3
"""Boot each build in QEMU, talk to the shell over UART, check the output.

Usage: smoke.py            (M3 and M0+ builds, plus both fault injections)
Env:   QEMU, OPT (passed to make)
"""
import os
import select
import subprocess
import sys
import time

QEMU = os.environ.get("QEMU", "qemu-system-arm")


def expect(proc, buf, needle, timeout=20.0):
    end = time.time() + timeout
    while needle not in buf[0]:
        left = end - time.time()
        if left <= 0 or not select.select([proc.stdout], [], [], left)[0]:
            raise AssertionError(f"timeout waiting for {needle!r}\n{buf[0]}")
        data = os.read(proc.stdout.fileno(), 4096)
        if not data:
            raise AssertionError(f"QEMU exited waiting for {needle!r}\n{buf[0]}")
        buf[0] += data.decode("ascii", "replace")
    head, _, buf[0] = buf[0].partition(needle)
    return head + needle


def send(proc, text):
    for ch in text:                      # CMSDK UART has a 1-byte RX buffer
        os.write(proc.stdin.fileno(), ch.encode())
        time.sleep(0.002)


def scenario(cpu, inject, steps):
    args = [f"CPU={cpu}", f"INJECT={inject}"]
    if "OPT" in os.environ:
        args.append(f"OPT={os.environ['OPT']}")
    subprocess.run(["make", "-s", *args], check=True, stdout=subprocess.DEVNULL)
    suffix = f"-inject{inject}" if inject else ""
    proc = subprocess.Popen(
        [QEMU, "-M", "mps2-an385", "-cpu", "cortex-m3",
         "-kernel", f"build/{cpu}{suffix}/kernel.elf", "-display", "none",
         "-serial", "stdio", "-monitor", "none", "-icount", "shift=5"],
        stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    buf = [""]
    try:
        for line, needles in steps:
            if line is not None:
                send(proc, line)
            for needle in needles:
                expect(proc, buf, needle)
        print(f"PASS {cpu} inject={inject}")
        return True
    except AssertionError as err:
        print(f"FAIL {cpu} inject={inject}: {err}")
        return False
    finally:
        proc.kill()
        proc.wait()


NORMAL = [
    (None, ["selftest crc32: PASS", "selftest frame+pool: PASS",
            "selftest context registers: PASS",
            "priority inheritance: PASS", "> "]),
    ("help\r", ["commands: tasks mem stats help", "> "]),
    ("tasks\r", ["demo    dead", "shell   ready", "idle    ready", "> "]),
    ("mem\r", ["in_use=0 peak=1 allocs=1 frees=1 fails=0 bad_frees=0 corrupt=0", "> "]),
    ("x" * 100 + "\r", ["line too long", "> "]),
    ("stats\r", ["rx_dropped=0 line_overflows=1", "> "]),
]

results = [scenario(cpu, 0, NORMAL) for cpu in ("cortex-m3", "cortex-m0plus")]
for cpu in ("cortex-m3", "cortex-m0plus"):
    results.append(scenario(cpu, 1, [(None, ["PANIC: stack overflow task=bad"])]))
    results.append(scenario(cpu, 2, [(None, ["PANIC: HardFault task=bad pc=0x"])]))
sys.exit(0 if all(results) else 1)
