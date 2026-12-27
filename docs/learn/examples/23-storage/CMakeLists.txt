cmake_minimum_required(VERSION 3.21)
find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})
project(storage LANGUAGES C ASM)
kw_add_image(lesson COMPONENTS ${KW_FIRMWARE_COMPONENTS}
    SOURCES ../21-uart/start.c main.c
    DT_OVERLAYS ${KW_ROOT}/tests/target/qemu/spi_guard.overlay.dts emmc.overlay.dts
    CONFIG KW_CFG_EMMC=1 KW_CFG_STORAGE=1 KW_CFG_FS=1 KW_CFG_FS_CACHE=512)
