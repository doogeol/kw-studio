# Reference Cortex-M4 board with FPU. TEMPORARY: no chip behind it, every number is a placeholder.
# FPU가 있는 Cortex-M4 기준 보드다. 실제 칩이 없어 모든 수치는 임시값이다.
set(KW_SOC          kwref_arm)
set(KW_CPU_DEFAULT  cortex-m4f)
set(KW_CPU_CHOICES  cortex-m4)
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_BOOT_VERSION=1
    KW_CFG_NUM_CORES=2 KW_CFG_IDLE_STACK_SIZE=256
    KW_CFG_I2C_TARGET=1
    KW_CFG_EMMC=1 KW_CFG_FS_CACHE=512)    # the cache of a file system on the eMMC: whole blocks of it
                                          # eMMC의 파일 시스템 캐시는 블록 전체를 단위로 쓴다.
# Identity in the header of an image file (PLACEHOLDER); the version of a release comes with -DKW_CFG_BOOT_VERSION=N.
# 이미지 파일 헤더의 식별 정보(PLACEHOLDER)다. 릴리스 버전은 -DKW_CFG_BOOT_VERSION=N으로 지정한다.
set(KW_BOARD_BOOT_BOARD_ID 0x0014)
