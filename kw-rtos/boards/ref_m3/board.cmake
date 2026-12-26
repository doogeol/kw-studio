# Reference Cortex-M3 board, the one that ROM code, BL1 and this firmware start on together (doc/boot.md). TEMPORARY: no chip
# behind it, every number is a placeholder.
set(KW_SOC          kwref_arm_m3)
set(KW_CPU_DEFAULT  cortex-m3)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_BOOT_VERSION=1
    KW_CFG_NUM_CORES=2
    KW_CFG_I2C_TARGET=1
    KW_CFG_EMMC=1 KW_CFG_FS_CACHE=512)    # the cache of a file system on the eMMC: whole blocks of it
# Identity in the header of an image file (boot contract 9.2, PLACEHOLDER); the version of a release comes with -DKW_CFG_BOOT_VERSION=N.
set(KW_BOARD_BOOT_BOARD_ID 0x0011)
