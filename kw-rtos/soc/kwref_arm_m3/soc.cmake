# PLACEHOLDER reference chip with a Cortex-M3: the chip whose ROM code and BL1 start this firmware. There is no part behind it; its
# numbers are those of the data sheet chip-kwref_arm_m3.md, which lies beside the boot contract. Derived from the template: two
# cores and one eMMC host (soc.dtsi).
set(KW_SOC_BASE kwref_arm)
# The CPU clock after a reset. No loader of this chip changes it, and kw_boot_init() stops when the information block says another.
set(KW_SOC_CONFIG KW_CFG_CPU_HZ=8000000)
# Identity in the header of an image file, boot contract 9.2: the number that ROM code and BL1 of this chip have, too.
set(KW_BOARD_BOOT_CHIP_ID 0x4B03)
