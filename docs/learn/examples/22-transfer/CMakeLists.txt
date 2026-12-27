cmake_minimum_required(VERSION 3.21)
find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})
project(transfer LANGUAGES C ASM)
kw_add_image(lesson COMPONENTS ${KW_FIRMWARE_COMPONENTS}
    SOURCES ../21-uart/start.c main.c DT_OVERLAYS models.overlay.dts)
