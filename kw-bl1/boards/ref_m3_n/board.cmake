# PLACEHOLDER derived board without eMMC (board.dts); a firmware on trial gets two starts.
# eMMC가 없는 가상 파생 보드다(board.dts). 시험 중인 펌웨어에 시작 기회를 두 번 준다.
set(KW_BOARD_BASE ref_m3)
set(KW_BOARD_CONFIG KW_CFG_BL1_TRIALS=2)
