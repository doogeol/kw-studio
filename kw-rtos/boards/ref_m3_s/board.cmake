# TEMPORARY, an example: a board derived from ref_m3, with the derived chip kwref_arm_s (board.dts).
# 임시 예제다. ref_m3에서 파생한 보드로 파생 칩 kwref_arm_s를 쓴다(board.dts).
set(KW_BOARD_BASE   ref_m3)
set(KW_SOC          kwref_arm_s)
set(KW_BOARD_CONFIG KW_CFG_NUM_CORES=2)
set(KW_BOARD_BOOT_BOARD_ID 0x0013)
