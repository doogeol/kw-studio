# Reference Cortex-M3 board. TEMPORARY: no chip behind it, every number is a placeholder.
set(KW_SOC          kwref_arm)
set(KW_CPU_DEFAULT  cortex-m3)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_NUM_CORES=4)
# Until step F3 (boards/ref_m3/board.dts):
set(KW_BOARD_PLACEHOLDER ON)
set(KW_BOARD_MEMORY rom=0x0:0x4000 code_ram=0x10000000:0x20000 data_ram=0x20000000:0x10000
    bl1=0x4000 cpus=4 irq_lines=32)
