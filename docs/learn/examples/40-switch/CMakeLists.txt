cmake_minimum_required(VERSION 3.21)
find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})
project(switch_demo LANGUAGES C ASM)
include_directories(${KW_ROOT}/tests/target)
kw_add_image(lesson COMPONENTS ${KW_FIRMWARE_COMPONENTS}
             SOURCES ${KW_ROOT}/samples/native/main.c main.c)
