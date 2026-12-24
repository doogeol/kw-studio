# A derived chip, as an example: emu_m0 with one core and less RAM. Runs on scripts/kwemu.
set(KW_SOC_BASE   emu_m0)
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP)
# Identity in the header of an image file. PLACEHOLDER, as is the chip.
set(KW_BOARD_BOOT_CHIP_ID 0x4B02)
