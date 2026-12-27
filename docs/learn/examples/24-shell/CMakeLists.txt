cmake_minimum_required(VERSION 3.21)
find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})
project(shell LANGUAGES C ASM)
kw_add_image(lesson COMPONENTS ${KW_FIRMWARE_COMPONENTS}
    SOURCES ../21-uart/start.c main.c
    CONFIG KW_CFG_SHELL=1 KW_CFG_LOG_LEVEL=3 KW_CFG_LOG_TEXT=1 KW_CFG_WORKQ=0)
