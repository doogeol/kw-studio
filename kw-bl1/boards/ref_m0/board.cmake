# PLACEHOLDER reference board: its chip, and the options of its BL1. The hardware is in board.dts.
set(KW_SOC kwref_arm)
set(KW_BOARD_CONFIG
  KW_CFG_BL1_VERSION=1)                 # the version field of the image header: raise it for every release
