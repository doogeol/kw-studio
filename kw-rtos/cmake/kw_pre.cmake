# First half of a build tree: everything that has to be known before project(), because project() is what looks for the
# compiler. Included by the CMakeLists.txt of this tree and by KwRtosConfig.cmake for an application outside of it.
# 빌드 트리의 앞부분으로 컴파일러를 찾는 project() 전에 알아야 할 모든 내용을 담는다. 이 트리의 CMakeLists.txt와 외부
# 애플리케이션용 KwRtosConfig.cmake에서 포함한다.
#
# Expects KW_ROOT, the absolute path of this tree. The caller says project() next, then includes kw_tree.cmake.
# board and its bases -> SoC and its bases -> CPU kind -> architecture, flags, toolchain file.
# KW_ROOT에 이 트리의 절대 경로를 지정해야 한다. 호출자는 다음에 project()를 호출한 뒤 kw_tree.cmake를 포함한다. 보드와 기반,
# SoC와 기반, CPU 종류 순으로 아키텍처, 플래그, 툴체인 파일을 결정한다.
if(CMAKE_BINARY_DIR STREQUAL CMAKE_SOURCE_DIR)
  message(FATAL_ERROR
    "Build outside the source tree: cmake -S . -B build/host\n"
    "CMake has already left CMakeCache.txt and CMakeFiles/ here: delete them.")
endif()

set(KW_BOARD sim CACHE STRING "Board to build for (a directory under boards/)")
set(KW_CPU "" CACHE STRING "CPU kind of include/kw/cpu_kind.h; empty: the board's default")
option(KW_ALLOW_PLACEHOLDER "Build for boards that describe TEMPORARY placeholder hardware" ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)       # for editors (kw compdb) and for kwbuild.py, which parses them without a GCC
                                            # 편집기(kw compdb)와 GCC 없이 파싱하는 kwbuild.py용이다.
include(${KW_ROOT}/cmake/python.cmake)          # KW_PYTHON
                                                # KW_PYTHON 설정
include(${KW_ROOT}/cmake/fixed_setting.cmake)
kw_fixed_setting(KW_BOARD CHECK_ONLY)

include(${KW_ROOT}/cmake/profile/small.cmake)   # KW_PROFILE_SMALL
                                                # KW_PROFILE_SMALL 설정
include(${KW_ROOT}/cmake/profile/test.cmake)    # KW_PROFILE_TEST
                                                # KW_PROFILE_TEST 설정
include(${KW_ROOT}/cmake/profile/field.cmake)   # KW_PROFILE_FIELD
                                                # KW_PROFILE_FIELD 설정
include(${KW_ROOT}/cmake/kw_chain.cmake)
kw_read_chain(board BOARD "${KW_BOARD}")
kw_read_chain(soc SOC "${KW_SOC}")
kw_chain_check()                     # KW_CHAIN_USES
                                     # KW_CHAIN_USES 설정
set(kw_cpu "$CACHE{KW_CPU}")
if(kw_cpu STREQUAL "")
  set(kw_cpu ${KW_CPU_DEFAULT})
elseif(NOT kw_cpu STREQUAL KW_CPU_DEFAULT AND NOT kw_cpu IN_LIST KW_CPU_CHOICES)
  message(FATAL_ERROR "Board ${KW_BOARD} is built for ${KW_CPU_DEFAULT} ${KW_CPU_CHOICES}, not for '${kw_cpu}'")
endif()
include(${KW_ROOT}/cmake/kw_cpu.cmake)
kw_cpu_select(${kw_cpu})
kw_fixed_setting(KW_CPU CHECK_ONLY)
# CMake takes a CMAKE_TOOLCHAIN_FILE of the shell as if it were given with -D: that one is for other projects.
# CMake는 셸의 CMAKE_TOOLCHAIN_FILE을 -D로 준 것처럼 받지만 그 값은 다른 프로젝트용이다.
if("${CMAKE_TOOLCHAIN_FILE}" STREQUAL "$ENV{CMAKE_TOOLCHAIN_FILE}")
  unset(CMAKE_TOOLCHAIN_FILE CACHE)
  unset(CMAKE_TOOLCHAIN_FILE)
endif()
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  set(CMAKE_TOOLCHAIN_FILE ${KW_ROOT}/cmake/toolchain/${KW_TOOLCHAIN}.cmake)
  # project() reads it, too, but after an error in there (no compiler) it goes
  # on to complain about the build program.
  # project()도 이 파일을 읽는다. 여기에서 컴파일러가 없어 오류가 나도 빌드 프로그램에 대한 오류까지 이어서 보고한다.
  include(${CMAKE_TOOLCHAIN_FILE})
endif()

# Every optimisation, debug and link flag is written in this tree: CMake must not add CFLAGS and LDFLAGS
# of the shell, nor the flags of CMAKE_BUILD_TYPE. An explicit -DCMAKE_C_FLAGS=... is taken over by kw_tree.cmake.
# 최적화, 디버그, 링크 플래그는 모두 이 트리에서 정한다. CMake가 셸의 CFLAGS와 LDFLAGS 또는 CMAKE_BUILD_TYPE의 플래그를 추가하면
# 안 된다. 명시한 -DCMAKE_C_FLAGS=...는 kw_tree.cmake에서 받는다.
unset(ENV{CFLAGS})
unset(ENV{ASMFLAGS})
unset(ENV{LDFLAGS})
