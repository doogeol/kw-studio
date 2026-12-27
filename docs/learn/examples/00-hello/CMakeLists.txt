cmake_minimum_required(VERSION 3.21)
find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})
project(hello LANGUAGES C ASM)

# 가상 칩의 콘솔을 직렬 장치로 연결한다. QEMU 보드에는 이미 연결돼 있다.
if(KW_BOARD STREQUAL "emu_m3")
  set(console DT_OVERLAYS ${KW_ROOT}/soc/emu_m0/console.overlay.dts)
endif()
include_directories(${KW_ROOT}/tests/target)
kw_add_image(lesson COMPONENTS ${KW_FIRMWARE_COMPONENTS}
             SOURCES ${KW_ROOT}/samples/native/main.c hello.c ${console})
