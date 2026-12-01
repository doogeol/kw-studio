# kw-rtos build
#   make test        build and run host tests (simulation port) on 1/2/4/16 cores
#   make arm         cross-compile kernel + framework + Cortex-M3 port + demo
#   make clean

HOST_CC   ?= cc
ARM_CC    ?= arm-none-eabi-gcc
BUILD     ?= build

KERNEL_SRC = kernel/kw_kernel.c kernel/kw_sync.c kernel/kw_smp.c fw/kw_fw.c
WARN       = -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes

HOST_FLAGS = -std=c11 -O2 -g $(WARN) -D_DEFAULT_SOURCE -pthread \
             -Iinclude -Ikernel -Iport/sim
ARM_FLAGS  = -std=c11 -Os -g $(WARN) -mcpu=cortex-m3 -mthumb -ffreestanding \
             -ffunction-sections -fdata-sections \
             -Iinclude -Ikernel -Iport/armv7m

TEST_CORES = 1 2 4 16

.PHONY: all test arm clean
all: test arm

test:
	@mkdir -p $(BUILD)
	@for n in $(TEST_CORES); do \
	  $(HOST_CC) $(HOST_FLAGS) -DKW_CFG_NUM_CORES=$$n $(KERNEL_SRC) \
	    port/sim/kw_port.c tests/test_main.c -o $(BUILD)/test_$$n || exit 1; \
	  echo "== $$n core(s) =="; $(BUILD)/test_$$n || exit 1; \
	done

arm:
	@mkdir -p $(BUILD)/arm
	$(ARM_CC) $(ARM_FLAGS) $(KERNEL_SRC) port/armv7m/kw_port.c \
	  examples/smp_demo/main.c examples/smp_demo/board_stub.c \
	  -nostartfiles -Wl,--gc-sections -Wl,-Texamples/smp_demo/link.ld \
	  -Wl,-Map=$(BUILD)/arm/smp_demo.map -o $(BUILD)/arm/smp_demo.elf
	arm-none-eabi-size $(BUILD)/arm/smp_demo.elf

clean:
	rm -rf $(BUILD)
