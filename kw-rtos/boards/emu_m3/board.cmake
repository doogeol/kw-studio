# Virtual Cortex-M3 board: runs on the simulator scripts/kwemu.
set(KW_SOC          emu_m3)
set(KW_CPU_DEFAULT  cortex-m3)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_BOOT_VERSION=1
    KW_CFG_NUM_CORES=2)
# Identity in the header of an image file (PLACEHOLDER); the version of a release comes with -DKW_CFG_BOOT_VERSION=N.
set(KW_BOARD_BOOT_BOARD_ID 0x0004)
set(KW_RUNNER_RUN kwemu)                    # the simulator of this tree: kw run
