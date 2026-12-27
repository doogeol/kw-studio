# emu_m0 with Cortex-M3 cores. Runs on scripts/kwemu.
# Cortex-M3 코어를 쓰는 emu_m0이다. scripts/kwemu에서 실행한다.
set(KW_SOC_BASE   emu_m0)
# The lock between the cores is that of emu_m0, the software lock. On a chip whose bus has a global exclusive monitor this
# line replaces it, together with KW_SOC_HAS_GLOBAL_MONITOR in kw_soc.h.
#   set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE)
# Identity in the header of an image file. PLACEHOLDER: 0x4B70..0x4B7F are numbers for tests, never for a part.
# 코어 간 잠금은 emu_m0의 소프트웨어 잠금을 쓴다. 버스에 전역 배타 모니터가 있는 칩은 위의 set(KW_SOC_CONFIG
# KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE)와 kw_soc.h의 KW_SOC_HAS_GLOBAL_MONITOR로 대체한다. 이미지 파일 헤더의 식별자는 임시
# 값이다. 0x4B70..0x4B7F는 테스트 전용 번호로 실제 부품에 쓰지 않는다.
set(KW_BOARD_BOOT_CHIP_ID 0x4B74)
