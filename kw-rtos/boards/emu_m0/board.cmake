# Virtual Cortex-M0 board: runs on the simulator scripts/kwemu.
set(KW_SOC          emu_m0)
set(KW_CPU_DEFAULT  cortex-m0)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_NUM_CORES=2)
# modhost is built for ref_m3 and the boards derived from it only, until step F6 gives it the image format of the others.
set(KW_BOARD_SKIP_IMAGES modhost)
