# Virtual Cortex-M0 board: runs on the simulator scripts/kwemu.
set(KW_SOC          emu_m0)
set(KW_CPU_DEFAULT  cortex-m0)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_NUM_CORES=2)
# Until step F3 (boards/emu_m0/board.dts):
set(KW_BOARD_PLACEHOLDER OFF)
set(KW_BOARD_MEMORY rom=0x0:0x4000 code_ram=0x10000000:0x20000 data_ram=0x20000000:0x10000
    bl1=0x4000 cpus=2 irq_lines=32)
# Until step F4 (no port of the kernel for this CPU):
set(KW_BOARD_SKIP_IMAGES smp_demo smp_demo_lto modhost)
