# A derived chip, as an example: emu_m0 with Cortex-M0+ cores, which have VTOR and an MPU. Runs on scripts/kwemu.
set(KW_SOC_BASE   emu_m0)
set(KW_SOC_CONFIG KW_CFG_VECTOR_MODE=KW_VECTOR_VTOR)
# Identity in the header of an image file. PLACEHOLDER: 0x4B70..0x4B7F are numbers for tests, never for a part.
set(KW_BOARD_BOOT_CHIP_ID 0x4B73)
