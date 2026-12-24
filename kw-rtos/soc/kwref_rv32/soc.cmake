# TEMPORARY template SoC of ref_rv32. There is no chip behind it: every address in this directory is a
# placeholder. RV32IMC has no atomic instructions: software lock.
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK)
