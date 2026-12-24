# TEMPORARY template SoC of the ARM reference boards. There is no chip behind it: every address and
# interrupt number in this directory is a placeholder.
# Software lock: whether the bus has a global exclusive monitor (needed for LDREX/STREX) is unknown.
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK)
# Identity in the header of an image file. PLACEHOLDER: 0x4B70..0x4B7F are numbers for tests, never for a part.
set(KW_BOARD_BOOT_CHIP_ID 0x4B70)
