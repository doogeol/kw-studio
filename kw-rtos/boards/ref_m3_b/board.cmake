# TEMPORARY, an example: ref_m3 fitted with the derived chip kwref_arm_b, whose DMA controller is another IP. No line of the
# devicetree of the board differs.
# 임시 예제다. ref_m3에 DMA 컨트롤러 IP가 다른 파생 칩 kwref_arm_b를 달았다. 보드 devicetree는 한 줄도 바뀌지 않는다.
set(KW_BOARD_BASE ref_m3)
set(KW_SOC        kwref_arm_b)
set(KW_BOARD_CONFIG KW_CFG_NUM_CORES=4)      # all cores of the template
                                             # 템플릿의 모든 코어
set(KW_BOARD_BOOT_BOARD_ID 0x0017)
