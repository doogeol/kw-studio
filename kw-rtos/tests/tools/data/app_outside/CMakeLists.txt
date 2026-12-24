# An application outside the tree of kw-rtos: this is the whole file. Configure it with -DKW_BOARD=<board>.
cmake_minimum_required(VERSION 3.21)
find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})
project(hello LANGUAGES C ASM)
kw_add_image(hello COMPONENTS ${KW_FIRMWARE_COMPONENTS} SOURCES main.c)
