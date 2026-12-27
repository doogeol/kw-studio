cmake_minimum_required(VERSION 3.21)
find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})
project(lesson LANGUAGES C ASM)
kw_add_image(lesson COMPONENTS ${KW_FIRMWARE_COMPONENTS} SOURCES main.c blob.S
             CONFIG KW_CFG_MODULES=1 EXPORTS libc EXPORTS_FOR score)
kw_add_module(score FIRMWARE lesson SOURCES score.c)
# 모듈을 먼저 만들고, 바이트가 바뀔 때마다 blob.S를 다시 조립한다.
add_dependencies(lesson.normal score)
set_source_files_properties(blob.S PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/score.kwm")
