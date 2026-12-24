# The board of the derived chip emu_m0_s: everything else is as on emu_m0.
set(KW_BOARD_BASE   emu_m0)
set(KW_SOC          emu_m0_s)
set(KW_BOARD_CONFIG KW_CFG_NUM_CORES=1)
# Until step F3 (soc/emu_m0_s/soc.dtsi):
set(KW_BOARD_MEMORY rom=0x0:0x4000 code_ram=0x10000000:0x18000 data_ram=0x20000000:0xC000
    bl1=0x4000 cpus=1 irq_lines=32)
