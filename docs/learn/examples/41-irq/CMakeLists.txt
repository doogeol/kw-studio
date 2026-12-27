cmake_minimum_required(VERSION 3.21)
find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})
project(irq_demo LANGUAGES C ASM)
include_directories(${KW_ROOT}/tests/target)
# 커널 시험용 가상 인터럽트 선 중 첫 번째만 쓴다.
kw_add_image(lesson COMPONENTS kernel work arch arch_kernel arch_common soc boot libc crc fmt
             SOURCES main.c CONFIG KW_CFG_DRIVER_MODEL=0
             DT_OVERLAYS ${KW_ROOT}/tests/target/kernel/prio.overlay.dts)
