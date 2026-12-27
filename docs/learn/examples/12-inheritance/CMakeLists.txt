cmake_minimum_required(VERSION 3.21)
find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})
project(lesson LANGUAGES C ASM)

# QEMU 종료용 test_exit()와 콘솔만 있으면 된다.
kw_component(practice SOURCES main.c INCLUDES ${KW_ROOT}/tests/target)
kw_add_image(lesson COMPONENTS ${KW_FIRMWARE_COMPONENTS} practice DT_DEVICES early)
