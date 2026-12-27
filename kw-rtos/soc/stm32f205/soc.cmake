# ST STM32F205 (soc.dtsi names the documents). The CPU clock is the one that the board makes: a board with another crystal or
# another PLL setting says so in its board.cmake and in the clock nodes.
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP KW_CFG_CPU_HZ=120000000)
# Identity in the header of an image file. PLACEHOLDER: 0x4B70..0x4B7F are numbers for tests, never for a part.
set(KW_BOARD_BOOT_CHIP_ID 0x4B77)
