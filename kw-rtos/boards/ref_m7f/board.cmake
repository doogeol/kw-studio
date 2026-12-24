# Reference Cortex-M7 board. TEMPORARY: no chip behind it, every number is a placeholder.
set(KW_SOC          kwref_arm)
set(KW_CPU_DEFAULT  cortex-m7f)
set(KW_CPU_CHOICES  cortex-m7fd cortex-m7)
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_BOOT_VERSION=1
    KW_CFG_NUM_CORES=2 KW_CFG_IDLE_STACK_SIZE=256
    KW_CFG_EMMC=1 KW_CFG_FS_CACHE=512)    # the cache of a file system on the eMMC: whole blocks of it
# modhost is built for ref_m3 and the boards derived from it only, until step F6 gives it the image format of the others.
set(KW_BOARD_SKIP_IMAGES modhost)
# Identity in the header of an image file (PLACEHOLDER); the version of a release comes with -DKW_CFG_BOOT_VERSION=N.
set(KW_BOARD_BOOT_BOARD_ID 0x0015)
