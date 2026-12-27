# RISC-V GCC (bare metal), or, with -DKW_FRONT_END_ONLY=ON, the host clang as a parser: it knows the
# instruction set but has no code generator for it. The CPU flags come from cmake/kw_cpu.cmake.
# 베어메탈용 RISC-V GCC를 쓴다. -DKW_FRONT_END_ONLY=ON이면 명령 집합을 알지만 코드 생성기가 없는 호스트 clang을 파서로 쓴다. CPU
# 플래그는 cmake/kw_cpu.cmake에서 가져온다.
set(CMAKE_SYSTEM_NAME      Generic)
set(CMAKE_SYSTEM_PROCESSOR riscv32)

set(KW_CROSS_COMPILE "" CACHE STRING
    "Prefix of the cross tools; empty: riscv32-unknown-elf-, riscv64-unknown-elf- or riscv-none-elf-")
option(KW_FRONT_END_ONLY "Only parse the sources with the host clang (scripts/kwbuild.py sets it)" OFF)
if(KW_FRONT_END_ONLY)
  find_program(CMAKE_C_COMPILER clang REQUIRED)
  set(CMAKE_C_COMPILER_FORCED TRUE)
  set(CMAKE_ASM_COMPILER_FORCED TRUE)
  set(CMAKE_EXPORT_COMPILE_COMMANDS ON)          # what kwbuild.py runs with -fsyntax-only
                                                 # kwbuild.py가 -fsyntax-only로 실행할 대상
else()
  if(KW_CROSS_COMPILE)
    find_program(CMAKE_C_COMPILER "${KW_CROSS_COMPILE}gcc")
  else()
    find_program(CMAKE_C_COMPILER NAMES riscv32-unknown-elf-gcc riscv64-unknown-elf-gcc riscv-none-elf-gcc)
  endif()
  if(NOT CMAKE_C_COMPILER)
    message(STATUS "KW_NOT_BUILT: no RISC-V GCC")  # one line, read by scripts/kwbuild.py
                                                   # scripts/kwbuild.py가 읽는 한 줄
    message(FATAL_ERROR
      "No RISC-V GCC (riscv32-unknown-elf-, riscv64-unknown-elf- or riscv-none-elf-gcc). Give the prefix: "
      "-DKW_CROSS_COMPILE=/path/to/bin/riscv32-unknown-elf- . Without one, scripts/kwbuild.py --boards ${KW_BOARD} "
      "parses the C sources. (arch/riscv has never been assembled or run.)")
  endif()
endif()
set(CMAKE_ASM_COMPILER ${CMAKE_C_COMPILER})
if(NOT KW_FRONT_END_ONLY)
  # <prefix>gcc-nm: it reads objects made for link-time optimisation, too (scripts/kwlint.py --nm).
  # <prefix>gcc-nm은 링크 시간 최적화용 오브젝트도 읽는다(scripts/kwlint.py --nm).
  string(REGEX REPLACE "gcc([^/]*)$" "gcc-nm\\1" KW_GCC_NM "${CMAKE_C_COMPILER}")
endif()
# CMake checks the compiler with small projects that read this file again, and they stop at a static library:
# a bare-metal program does not link without a board.
# CMake는 이 파일을 다시 읽는 작은 프로젝트로 컴파일러를 검사한다. 베어메탈 프로그램은 보드 없이 링크할 수 없어 정적
# 라이브러리까지만 만든다.
set(CMAKE_TRY_COMPILE_PLATFORM_VARIABLES CMAKE_C_COMPILER KW_FRONT_END_ONLY)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
