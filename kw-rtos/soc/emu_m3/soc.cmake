# emu_m0 with Cortex-M3 cores. Runs on scripts/kwemu.
set(KW_SOC_BASE   emu_m0)
# The lock between the cores is that of emu_m0, the software lock. On a chip whose bus has a global exclusive monitor this
# line replaces it, together with KW_SOC_HAS_GLOBAL_MONITOR in kw_soc.h. KW_CFG_KLOCK_FAIR=1: without it a third core may
# wait for the kernel lock for ever while two others take turns.
#   set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE KW_CFG_KLOCK_FAIR=1)
# Identity in the header of an image file. PLACEHOLDER: 0x4B70..0x4B7F are numbers for tests, never for a part.
set(KW_BOARD_BOOT_CHIP_ID 0x4B74)
