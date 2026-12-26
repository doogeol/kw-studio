# TEMPORARY template SoC of the ARM reference boards. There is no chip behind it: every address and
# interrupt number in this directory is a placeholder. The chip whose ROM code and BL1 start this firmware is kwref_arm_m3, derived
# from this one; kwref_arm_m0 has the identity of their Cortex-M0 chip and nothing else of it. The template and the examples
# kwref_arm_b, _r1 and _s have test numbers and are not the chips that the ROM code and the BL1 call by these names.
# Software lock: whether the bus has a global exclusive monitor (needed for LDREX/STREX) is unknown.
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK)
# Identity in the header of an image file. PLACEHOLDER: 0x4B70..0x4B7F are numbers for tests, never for a part.
set(KW_BOARD_BOOT_CHIP_ID 0x4B70)
