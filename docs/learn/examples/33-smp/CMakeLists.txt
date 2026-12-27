cmake_minimum_required(VERSION 3.21)
find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})
project(lesson LANGUAGES C ASM)
kw_add_image(lesson COMPONENTS ${KW_FIRMWARE_COMPONENTS} SOURCES main.c
             DT_OVERLAYS ${KW_ROOT}/soc/emu_m0/console.overlay.dts)
