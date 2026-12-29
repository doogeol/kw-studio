# The board of the derived chip emu_m3_c16, 16 cores: everything else is as on emu_m3.
# 코어가 16개인 파생 칩 emu_m3_c16의 보드다. 나머지는 emu_m3와 같다.
set(KW_BOARD_BASE   emu_m3)
set(KW_SOC          emu_m3_c16)
set(KW_BOARD_CONFIG KW_CFG_NUM_CORES=16 KW_CFG_CPU_HZ=150000000)
set(KW_BOARD_BOOT_BOARD_ID 0x0006)
