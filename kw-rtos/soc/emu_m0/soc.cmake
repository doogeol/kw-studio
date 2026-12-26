# The chip that scripts/kwemu simulates (registers: scripts/kwemu/devices.py).
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK)
# Identity in the header of an image file. PLACEHOLDER, as is the chip: the boot contract gives this number to another chip, kwref_arm of
# the ROM code and the BL1, and no loader starts an image of this one.
set(KW_BOARD_BOOT_CHIP_ID 0x4B01)
