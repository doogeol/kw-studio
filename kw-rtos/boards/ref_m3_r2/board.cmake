# TEMPORARY, an example: board revision r2 of ref_m3, fitted with chip revision r1.
# 임시 예제로 ref_m3 보드 리비전 r2에 칩 리비전 r1을 달았다.
set(KW_BOARD_BASE ref_m3)
set(KW_SOC        kwref_arm_r1)
set(KW_BOARD_CONFIG KW_CFG_NUM_CORES=4)      # all cores of the template
                                             # 템플릿의 모든 코어
set(KW_BOARD_BOOT_BOARD_ID 0x0012)
