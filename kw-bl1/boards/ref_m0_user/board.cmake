# Test board: slots in the user area of the eMMC (board.dts), the state block by a plain write.
# 테스트 보드다. slot은 eMMC 사용자 영역에 있고(board.dts) 상태 블록은 일반 쓰기로 기록한다.
set(KW_BOARD_BASE ref_m0)
set(KW_BOARD_CONFIG KW_CFG_BL1_EMMC_RELIABLE=0)
