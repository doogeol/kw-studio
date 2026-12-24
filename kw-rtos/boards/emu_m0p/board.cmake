# The board of the derived chip emu_m0p: runs with the stack guard, everything else is as on emu_m0.
set(KW_BOARD_BASE   emu_m0)
set(KW_SOC          emu_m0p)
set(KW_CPU_DEFAULT  cortex-m0plus)
set(KW_BOARD_CONFIG KW_CFG_MPU_STACK_GUARD=1 KW_CFG_IDLE_STACK_SIZE=192)
set(KW_BOARD_BOOT_BOARD_ID 0x0003)
