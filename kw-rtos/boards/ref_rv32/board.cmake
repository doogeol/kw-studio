# Reference RV32IMC board. TEMPORARY: no chip behind it, every number is a placeholder.
set(KW_SOC          kwref_rv32)
set(KW_CPU_DEFAULT  rv32imc)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_NUM_CORES=2 KW_CFG_IDLE_STACK_SIZE=256)
set(KW_BOARD_NOT_IN_ALL "arch/riscv has never been assembled or run")
# Modules on this CPU have not been tried yet:
set(KW_BOARD_SKIP_IMAGES modhost)
