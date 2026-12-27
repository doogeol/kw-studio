# Reference Cortex-M0 board. TEMPORARY: no chip behind it, every number is a placeholder.
# Cortex-M0 기준 보드다. 실제 칩이 없어 모든 수치는 임시값이다.
set(KW_SOC          kwref_arm_m0)
set(KW_CPU_DEFAULT  cortex-m0)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_BOOT_VERSION=1
    KW_CFG_NUM_CORES=2)
# Identity in the header of an image file (PLACEHOLDER); the version of a release comes with -DKW_CFG_BOOT_VERSION=N.
# 이미지 파일 헤더의 식별 정보(PLACEHOLDER)다. 릴리스 버전은 -DKW_CFG_BOOT_VERSION=N으로 지정한다.
set(KW_BOARD_BOOT_BOARD_ID 0x0010)
