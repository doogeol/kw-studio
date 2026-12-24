# Reference Cortex-M3 board. TEMPORARY: no chip behind it, every number is a placeholder.
set(KW_SOC          kwref_arm)
set(KW_CPU_DEFAULT  cortex-m3)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_NUM_CORES=4)
