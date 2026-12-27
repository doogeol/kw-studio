# TEMPORARY, an example: a board derived from ref_m3 without eMMC; its boot slots are in the SPI NOR (board.dts).
# 임시 예제다. ref_m3에서 eMMC를 뺀 파생 보드로 부팅 slot은 SPI NOR에 있다(board.dts).
set(KW_BOARD_BASE   ref_m3)
set(KW_BOARD_CONFIG KW_CFG_EMMC=0)
set(KW_BOARD_BOOT_BOARD_ID 0x001A)
