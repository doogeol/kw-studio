# TEMPORARY template SoC of the ARM reference boards. There is no chip behind it: every address and
# interrupt number in this directory is a placeholder.
# Software lock: whether the bus has a global exclusive monitor (needed for LDREX/STREX) is unknown.
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK)
