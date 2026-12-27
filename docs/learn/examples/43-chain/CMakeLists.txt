cmake_minimum_required(VERSION 3.21)
find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})
project(chain LANGUAGES C ASM)

# 부트 실습에 필요한 장치만 남긴다. 수신 링은 블록을 쓰는 동안의 입력을 받는다.
kw_add_image(lesson COMPONENTS kernel work arch arch_kernel arch_common soc board boot crc
                               storage shell fmt err libc
             SOURCES main.c
             DT_OVERLAYS ${KW_ROOT}/samples/boot_shell/kwref_arm_m3.overlay.dts
             CONFIG KW_CFG_STORAGE=1 KW_CFG_UPDATE=1 KW_CFG_SHELL=1
                    KW_CFG_UPDATE_SHELL=1 KW_CFG_SERIAL_RX_RING=256)
