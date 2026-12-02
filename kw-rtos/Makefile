# kw-rtos build
#   make test        build and run host tests (simulation port) on 1/2/4/16 cores
#   make arm         cross-compile kernel + framework + Cortex-M3 port + demo
#   make modules     build the modhost firmware and the example .kwm modules
#   make test-modules  load and run the modules in a Cortex-M3 emulator
#                    (needs: pip install unicorn; set PYTHON= to that python)
#   make clean

HOST_CC   ?= cc
ARM_CC    ?= arm-none-eabi-gcc
BUILD     ?= build

KERNEL_SRC = kernel/kw_kernel.c kernel/kw_sync.c kernel/kw_smp.c kernel/kw_ipc.c kernel/kw_heap.c \
             kernel/kw_fault.c \
             fw/kw_fw.c fw/kw_work.c
WARN       = -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes

# littlefs (third_party/littlefs, v2.11.3). These options must be the same
# for lfs.c and for every file that includes kw/kw_fs.h.
LFS_DIR    = third_party/littlefs
LFS_DEFS   = -DLFS_NO_MALLOC -DLFS_THREADSAFE -DLFS_NO_ASSERT -DLFS_NO_DEBUG \
             -DLFS_NO_WARN -DLFS_NO_ERROR -DLFS_NAME_MAX=63 -I$(LFS_DIR)
FS_SRC     = fs/kw_fs.c fs/kw_fs_shell.c

HOST_FLAGS = -std=c11 -O2 -g $(WARN) -D_DEFAULT_SOURCE -pthread -DKW_CFG_LOCK_STATS=1 \
             -Iinclude -Ikernel -Iport/sim $(LFS_DEFS)
ARM_FLAGS  = -std=c11 -Os -g $(WARN) -mcpu=cortex-m3 -mthumb -ffreestanding \
             -ffunction-sections -fdata-sections \
             -Iinclude -Ikernel -Iport/armv7m

TEST_CORES = 1 2 4 16
# The same suite again with tickless idle (shared clock + alarm).
TICKLESS_CORES = 1 4 16

.PHONY: all test arm modules test-modules clean
all: test arm

# Third-party code is built without our warning flags.
$(BUILD)/lfs_host.o: $(LFS_DIR)/lfs.c $(LFS_DIR)/lfs_util.c
	@mkdir -p $(BUILD)
	$(HOST_CC) -std=c99 -O2 $(LFS_DEFS) -c $(LFS_DIR)/lfs.c -o $(BUILD)/lfs_host_1.o
	$(HOST_CC) -std=c99 -O2 $(LFS_DEFS) -c $(LFS_DIR)/lfs_util.c -o $(BUILD)/lfs_host_2.o
	ld -r $(BUILD)/lfs_host_1.o $(BUILD)/lfs_host_2.o -o $@

test: $(BUILD)/lfs_host.o
	@mkdir -p $(BUILD)
	@for n in $(TEST_CORES); do \
	  $(HOST_CC) $(HOST_FLAGS) -DKW_CFG_NUM_CORES=$$n $(KERNEL_SRC) $(FS_SRC) \
	    mod/kw_module.c shell/kw_shell.c port/sim/kw_port.c tests/test_main.c \
	    tests/test_fs.c tests/test_sched.c $(BUILD)/lfs_host.o -o $(BUILD)/test_$$n || exit 1; \
	  echo "== $$n core(s) =="; $(BUILD)/test_$$n || exit 1; \
	done
	@for n in $(TICKLESS_CORES); do \
	  $(HOST_CC) $(HOST_FLAGS) -DKW_CFG_NUM_CORES=$$n -DKW_CFG_TICKLESS=1 $(KERNEL_SRC) $(FS_SRC) \
	    mod/kw_module.c shell/kw_shell.c port/sim/kw_port.c tests/test_main.c \
	    tests/test_fs.c tests/test_sched.c $(BUILD)/lfs_host.o -o $(BUILD)/test_tl_$$n || exit 1; \
	  echo "== $$n core(s), tickless =="; $(BUILD)/test_tl_$$n || exit 1; \
	done

arm:
	@mkdir -p $(BUILD)/arm
	$(ARM_CC) $(ARM_FLAGS) $(KERNEL_SRC) port/armv7m/kw_port.c \
	  examples/smp_demo/main.c examples/smp_demo/board_stub.c \
	  -nostartfiles -Wl,--gc-sections -Wl,-Texamples/smp_demo/link.ld \
	  -Wl,-Map=$(BUILD)/arm/smp_demo.map -o $(BUILD)/arm/smp_demo.elf
	arm-none-eabi-size $(BUILD)/arm/smp_demo.elf

# ---- loadable modules ---------------------------------------------------
PYTHON    ?= python3
MB         = $(BUILD)/mod
HOST_ELF   = $(MB)/modhost.elf
MOD_NAMES  = hello_drv counter_app shellcmd_drv
KWMS       = $(MOD_NAMES:%=$(MB)/%.kwm)

# Firmware that accepts modules. No --gc-sections: modules may call any
# kernel function, so none may be dropped. Linked twice: the build ID is
# derived from the first link and attached as an absolute symbol, which
# cannot move anything.
HOST_SRC   = $(KERNEL_SRC) $(FS_SRC) mod/kw_module.c shell/kw_shell.c port/armv7m/kw_port.c examples/modhost/main.c
HOST_LINK  = $(ARM_CC) -std=c11 -Os $(WARN) -mcpu=cortex-m3 -mthumb -ffreestanding \
             -DKW_CFG_NUM_CORES=1 -Iinclude -Ikernel -Iport/armv7m -Iexamples/modhost \
             $(LFS_DEFS) $(HOST_SRC) $(MB)/lfs_arm_1.o $(MB)/lfs_arm_2.o -nostartfiles -Wl,-Texamples/modhost/link.ld -lc -lgcc

# Module flags: every reference is PC-relative or a plain 32-bit word.
MOD_FLAGS  = -std=c11 -Os $(WARN) -mcpu=cortex-m3 -mthumb -ffreestanding \
             -mlong-calls -mword-relocations -fno-common -fno-unwind-tables \
             -fno-asynchronous-unwind-tables -DKW_CFG_NUM_CORES=1 \
             -Iinclude -Iexamples/modhost $(LFS_DEFS) -nostdlib -nostartfiles \
             -Wl,-q -Wl,-Ttools/kwmod.ld -Wl,--just-symbols=$(HOST_ELF) \
             -Wl,--no-warn-rwx-segments

$(HOST_ELF): $(HOST_SRC) $(wildcard include/kw/*.h kernel/*.h examples/modhost/*.h) examples/modhost/link.ld
	@mkdir -p $(MB)
	$(ARM_CC) -std=c99 -Os -mcpu=cortex-m3 -mthumb -ffreestanding $(LFS_DEFS) -c $(LFS_DIR)/lfs.c -o $(MB)/lfs_arm_1.o
	$(ARM_CC) -std=c99 -Os -mcpu=cortex-m3 -mthumb -ffreestanding $(LFS_DEFS) -c $(LFS_DIR)/lfs_util.c -o $(MB)/lfs_arm_2.o
	$(HOST_LINK) -Wl,--defsym=kw_build_id_sym=0 -o $@.pass1
	$(HOST_LINK) -Wl,--defsym=kw_build_id_sym=`$(PYTHON) tools/kwmod.py buildid $@.pass1` -o $@
	@test `$(PYTHON) tools/kwmod.py buildid $@` = `$(PYTHON) tools/kwmod.py buildid $@.pass1` \
	  || { echo "build ID changed between link passes"; exit 1; }
	@echo "kernel build ID `$(PYTHON) tools/kwmod.py buildid $@`"

$(MB)/%.kwm: examples/modules/%.c $(HOST_ELF) tools/kwmod.py tools/kwmod.ld
	$(ARM_CC) $(MOD_FLAGS) $< -lgcc -o $(MB)/$*.elf
	$(PYTHON) tools/kwmod.py pack $(MB)/$*.elf $(HOST_ELF) -o $@

modules: $(KWMS)
	@ls -l $(MB)/*.kwm | awk '{print $$5, $$9}'

test-modules: modules
	$(PYTHON) tests/emu_modules.py $(HOST_ELF) $(MB)

clean:
	rm -rf $(BUILD)
