# Reference RV32IMC board. TEMPORARY: no chip behind it, every number is a placeholder.
# RV32IMC 기준 보드다. 실제 칩이 없어 모든 수치는 임시값이다.
set(KW_SOC          kwref_rv32)
set(KW_CPU_DEFAULT  rv32imc)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_BOOT_VERSION=1
    KW_CFG_NUM_CORES=2 KW_CFG_IDLE_STACK_SIZE=256)
set(KW_BOARD_NOT_IN_ALL "experimental RISC-V port, untested on hardware")
# Modules on this CPU have not been tried yet:
# 이 CPU에서는 아직 모듈을 시험하지 않았다.
set(KW_BOARD_SKIP_IMAGES modhost)
# Identity in the header of an image file (PLACEHOLDER); the version of a release comes with -DKW_CFG_BOOT_VERSION=N.
# 이미지 파일 헤더의 식별 정보(PLACEHOLDER)다. 릴리스 버전은 -DKW_CFG_BOOT_VERSION=N으로 지정한다.
set(KW_BOARD_BOOT_BOARD_ID 0x0016)
