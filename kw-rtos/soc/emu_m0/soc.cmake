# The chip that scripts/kwemu simulates (registers: scripts/kwemu/devices.py).
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK)
# Identity in the header of an image file. PLACEHOLDER, as is the chip.
set(KW_BOARD_BOOT_CHIP_ID 0x4B01)
