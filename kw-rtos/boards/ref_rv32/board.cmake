# Reference RV32IMC board. TEMPORARY: no chip behind it, every number is a placeholder.
set(KW_SOC          kwref_rv32)
set(KW_CPU_DEFAULT  rv32imc)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_NUM_CORES=2 KW_CFG_IDLE_STACK_SIZE=256)
# Until step F3 (boards/ref_rv32/board.dts):
set(KW_BOARD_PLACEHOLDER ON)
set(KW_BOARD_MEMORY rom=0x0:0x4000 code_ram=0x10000000:0x20000 data_ram=0x20000000:0x10000
    bl1=0x4000 cpus=2 irq_lines=32)
# Until step F4 (no port of the kernel for this CPU):
set(KW_BOARD_SKIP_IMAGES smp_demo smp_demo_lto modhost)
