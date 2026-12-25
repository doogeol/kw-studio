# Arm's board V2M-MPS2 with a Cortex-M4 and FPU (application note AN386): machine mps2-an386 of QEMU. Everything else is as
# on qemu_m3.
set(KW_BOARD_BASE   qemu_m3)
set(KW_SOC          mps2_an386)
set(KW_CPU_DEFAULT  cortex-m4f)
set(KW_CPU_CHOICES  cortex-m4)
set(KW_BOARD_CONFIG KW_CFG_IDLE_STACK_SIZE=256)
set(KW_BOARD_BOOT_BOARD_ID 0x0022)
set(KW_RUNNER_RUN "qemu-system-arm -M mps2-an386 -display none -monitor none -serial stdio -nic none -semihosting-config enable=on,target=native -kernel {elf}")
