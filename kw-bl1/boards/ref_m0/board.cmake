# PLACEHOLDER reference board: its chip, and the options of its BL1. The hardware is in board.dts.
# 참조용 가상 보드의 칩과 BL1 옵션이다. 하드웨어 정보는 board.dts에 있다.
set(KW_SOC kwref_arm)
set(KW_BOARD_CONFIG
  KW_CFG_BL1_VERSION=1)                 # the version field of the image header: raise it for every release
                                        # 이미지 헤더의 버전 필드다. 릴리스할 때마다 올린다.
