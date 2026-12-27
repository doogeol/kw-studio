# Virtual Cortex-M3 board: runs on the simulator scripts/kwemu.
# scripts/kwemu 시뮬레이터에서 실행하는 가상 Cortex-M3 보드다.
set(KW_SOC          emu_m3)
set(KW_CPU_DEFAULT  cortex-m3)
set(KW_CPU_CHOICES  )
set(KW_BOARD_CONFIG ${KW_PROFILE_SMALL}
    KW_CFG_BOOT_VERSION=1
    KW_CFG_NUM_CORES=2)
# Identity in the header of an image file (PLACEHOLDER); the version of a release comes with -DKW_CFG_BOOT_VERSION=N.
# 이미지 파일 헤더의 식별 정보(PLACEHOLDER)다. 릴리스 버전은 -DKW_CFG_BOOT_VERSION=N으로 지정한다.
set(KW_BOARD_BOOT_BOARD_ID 0x0004)
set(KW_RUNNER_RUN kwemu)                    # the simulator of this tree: kw run
                                            # 이 트리의 시뮬레이터는 kw run으로 실행한다.
