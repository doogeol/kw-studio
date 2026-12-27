# GNU Arm Embedded toolchain (bare metal). The CPU flags come from cmake/kw_cpu.cmake.
# 베어메탈용 GNU Arm Embedded 툴체인이다. CPU 플래그는 cmake/kw_cpu.cmake에서 가져온다.
set(CMAKE_SYSTEM_NAME      Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

# KW_CROSS_COMPILE chooses the installation; -DCMAKE_C_COMPILER=... works as
# well. CMake finds the other tools beside the compiler.
# KW_CROSS_COMPILE로 설치본을 고른다. -DCMAKE_C_COMPILER=...도 쓸 수 있다. CMake가 컴파일러 옆에서 다른 도구를 찾는다.
set(KW_CROSS_COMPILE arm-none-eabi- CACHE STRING
    "Prefix of the cross tools, with their directory if it is not in PATH")
find_program(CMAKE_C_COMPILER "${KW_CROSS_COMPILE}gcc")
if(NOT CMAKE_C_COMPILER)
  message(STATUS "KW_NOT_BUILT: no ${KW_CROSS_COMPILE}gcc")      # one line, read by scripts/kwbuild.py
      # scripts/kwbuild.py가 읽는 한 줄
  message(FATAL_ERROR
    "${KW_CROSS_COMPILE}gcc not found. If the tools are not in PATH, give the "
    "prefix with an absolute directory: "
    "-DKW_CROSS_COMPILE=/path/to/bin/arm-none-eabi-")
endif()
set(CMAKE_ASM_COMPILER ${CMAKE_C_COMPILER})
# <prefix>gcc-nm: it reads objects made for link-time optimisation, too (scripts/kwlint.py --nm).
# <prefix>gcc-nm은 링크 시간 최적화용 오브젝트도 읽는다(scripts/kwlint.py --nm).
string(REGEX REPLACE "gcc([^/]*)$" "gcc-nm\\1" KW_GCC_NM "${CMAKE_C_COMPILER}")

# CMake checks the compiler with small projects that read this file again. They
# take the compiler found above, and they stop at a static library, because a
# bare-metal program does not link without a board.
# CMake는 이 파일을 다시 읽는 작은 프로젝트로 컴파일러를 검사한다. 위에서 찾은 컴파일러를 쓰며 베어메탈 프로그램은 보드 없이
# 링크할 수 없어 정적 라이브러리까지만 만든다.
set(CMAKE_TRY_COMPILE_PLATFORM_VARIABLES CMAKE_C_COMPILER)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
