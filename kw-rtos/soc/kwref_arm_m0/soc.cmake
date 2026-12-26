# TEMPORARY: the placeholder SoC as the chip with two Cortex-M0 that the ROM code and the BL1 call kwref_arm. Only the identity
# is the same. The chip of those projects has 8 MHz after a reset (here KW_CFG_CPU_HZ is 100 MHz), and its eMMC host, SPI controller,
# UART and core number are at other addresses. So the ROM code accepts an image of this chip, and the image cannot run there.
set(KW_SOC_BASE kwref_arm)
# Identity in the header of an image file, boot contract 9.2. emu_m0, the chip of the simulator, has the same number: the board
# ids tell their images apart.
set(KW_BOARD_BOOT_CHIP_ID 0x4B01)
