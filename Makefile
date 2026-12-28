CROSS   ?= arm-none-eabi-
CPU     ?= cortex-m3
INJECT  ?= 0
HOSTCC  ?= gcc
QEMU    ?= qemu-system-arm
OPT     ?= -O2

BUILD := build/$(CPU)$(if $(filter-out 0,$(INJECT)),-inject$(INJECT))
HOSTB := build/host-$(notdir $(HOSTCC))

INC := -Iinclude -Ikernel -Imm -Idrivers -Ishell -Iutil -Iarch/cortex-m
WARN := -std=c11 -Wall -Wextra -Werror -pedantic -Wshadow -Wconversion \
        -Wstrict-prototypes -Wmissing-prototypes -Wundef

PORTABLE := kernel/sched.c kernel/sync.c kernel/kernel.c mm/pool.c \
            drivers/ringbuf.c shell/shell.c util/crc32.c util/frame.c \
            util/fmt.c util/watchdog.c
TARGET_SRC := $(PORTABLE) app/main.c app/regcheck.c drivers/uart_cmsdk.c util/fault.c \
              util/libc_min.c arch/cortex-m/port.c arch/cortex-m/startup.c

TFLAGS := -mcpu=$(CPU) -mthumb -ffreestanding -fno-common $(OPT) -g3 \
          -ffunction-sections -fdata-sections -fno-tree-loop-distribute-patterns \
          -DINJECT=$(INJECT) $(WARN) $(INC) -MMD -MP
TLINK  := -mcpu=$(CPU) -mthumb -nostdlib -Tarch/cortex-m/mps2_an385.ld \
          -Wl,--gc-sections -Wl,--fatal-warnings -Wl,-Map=$(BUILD)/kernel.map

TOBJ := $(TARGET_SRC:%.c=$(BUILD)/%.o)
ELF  := $(BUILD)/kernel.elf

HOST_SRC := $(filter-out util/watchdog.c,$(PORTABLE)) util/watchdog.c tests/host/port_host.c
HOST_TESTS := tests/host/test_main.c tests/host/test_mem.c tests/host/test_util.c \
              tests/host/test_sched.c tests/host/test_stress.c
HOSTFLAGS := $(WARN) $(INC) -Itests/host -g -O1 -fno-omit-frame-pointer -pthread

.PHONY: all m3 m0plus qemu qemu-test host-test tsan check clean
all: $(ELF)
m3:     ; $(MAKE) CPU=cortex-m3
m0plus: ; $(MAKE) CPU=cortex-m0plus

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CROSS)gcc $(TFLAGS) -c $< -o $@

$(ELF): $(TOBJ) arch/cortex-m/mps2_an385.ld
	$(CROSS)gcc $(TLINK) $(TOBJ) -lgcc -o $@
	$(CROSS)size $@

# Exit QEMU with Ctrl-A then X. An M0+ build runs on the same M3 machine.
qemu: $(ELF)
	$(QEMU) -M mps2-an385 -cpu cortex-m3 -kernel $(ELF) -nographic -icount shift=5

qemu-test:
	python3 tests/qemu/smoke.py

host-test:
	@mkdir -p $(HOSTB)
	$(HOSTCC) $(HOSTFLAGS) -fsanitize=address,undefined -fno-sanitize-recover=all \
	    $(HOST_SRC) $(HOST_TESTS) -o $(HOSTB)/test_asan
	$(HOSTB)/test_asan

tsan:
	@mkdir -p $(HOSTB)
	$(HOSTCC) $(HOSTFLAGS) -fsanitize=thread -fno-sanitize-recover=all \
	    $(HOST_SRC) tests/host/tsan_main.c -o $(HOSTB)/test_tsan
	TSAN_OPTIONS=halt_on_error=1 $(HOSTB)/test_tsan

check:
	$(MAKE) host-test HOSTCC=gcc
	$(MAKE) host-test HOSTCC=clang
	$(MAKE) tsan HOSTCC=gcc
	$(MAKE) tsan HOSTCC=clang
	$(MAKE) qemu-test

clean:
	rm -rf build

-include $(TOBJ:.o=.d)
