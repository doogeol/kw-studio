# TEMPORARY, an example: a board derived from ref_m3 without eMMC; its boot slots are in the SPI NOR (board.dts).
set(KW_BOARD_BASE   ref_m3)
set(KW_BOARD_CONFIG KW_CFG_EMMC=0)
set(KW_BOARD_BOOT_BOARD_ID 0x001A)
