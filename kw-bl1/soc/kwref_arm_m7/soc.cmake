# Test chip: Cortex-M7 with FPU, which BL1 does not use, and the DW MSHC eMMC host.
# 테스트 칩은 FPU가 있는 Cortex-M7과 DW MSHC eMMC 호스트를 쓴다. BL1은 FPU를 쓰지 않는다.
set(KW_SOC_BASE kwref_arm)
set(KW_CPU cortex-m7)
