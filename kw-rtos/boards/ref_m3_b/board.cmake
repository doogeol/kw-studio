# TEMPORARY, an example: ref_m3 fitted with the derived chip kwref_arm_b, whose DMA controller is another IP. No line of the
# devicetree of the board differs.
set(KW_BOARD_BASE ref_m3)
set(KW_SOC        kwref_arm_b)
set(KW_BOARD_CONFIG KW_CFG_NUM_CORES=4)      # all cores of the template
set(KW_BOARD_BOOT_BOARD_ID 0x0017)
