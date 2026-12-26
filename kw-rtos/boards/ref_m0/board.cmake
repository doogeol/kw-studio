# Reference Cortex-M0 board. TEMPORARY: no chip behind it, every number is a placeholder.
set(KW_SOC          kwref_arm_m0)
set(KW_CPU_DEFAULT  cortex-m0)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_BOOT_VERSION=1
    KW_CFG_NUM_CORES=2)
# Identity in the header of an image file (PLACEHOLDER); the version of a release comes with -DKW_CFG_BOOT_VERSION=N.
set(KW_BOARD_BOOT_BOARD_ID 0x0010)
