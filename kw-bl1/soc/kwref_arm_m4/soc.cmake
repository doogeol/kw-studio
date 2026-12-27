# Test chip: Cortex-M4F, whose FPU BL1 does not use, and the DWC_mshc eMMC host.
# 테스트 칩은 Cortex-M4F와 DWC_mshc eMMC 호스트를 쓴다. BL1은 FPU를 쓰지 않는다.
set(KW_SOC_BASE kwref_arm)
set(KW_CPU cortex-m4)
