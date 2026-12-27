# Arm's board V2M-MPS2+ with a Cortex-M7, FPU and caches (application note AN500): machine mps2-an500 of QEMU. Everything
# else is as on qemu_m3.
# Cortex-M7, FPU, 캐시가 있는 Arm V2M-MPS2+ 보드다(애플리케이션 노트 AN500). QEMU의 mps2-an500 머신이며 나머지는 qemu_m3와 같다.
set(KW_BOARD_BASE   qemu_m3)
set(KW_SOC          mps2_an500)
set(KW_CPU_DEFAULT  cortex-m7f)
set(KW_CPU_CHOICES  cortex-m7fd cortex-m7)
set(KW_BOARD_CONFIG KW_CFG_IDLE_STACK_SIZE=256 KW_CFG_ARM_CACHE=1)
set(KW_BOARD_BOOT_BOARD_ID 0x0023)
set(KW_RUNNER_RUN "qemu-system-arm -M mps2-an500 -display none -monitor none -serial stdio -nic none -semihosting-config enable=on,target=native -kernel {elf}")
