# First half of a build tree: everything that has to be known before project(), because project() is what looks for the
# compiler. Included by the CMakeLists.txt of this tree and by KwRtosConfig.cmake for an application outside of it.
#
# Expects KW_ROOT, the absolute path of this tree. The caller says project() next, then includes kw_tree.cmake.
# board and its bases -> SoC and its bases -> CPU kind -> architecture, flags, toolchain file.
if(CMAKE_BINARY_DIR STREQUAL CMAKE_SOURCE_DIR)
  message(FATAL_ERROR
    "Build outside the source tree: cmake -S . -B build/host\n"
    "CMake has already left CMakeCache.txt and CMakeFiles/ here: delete them.")
endif()

set(KW_BOARD sim CACHE STRING "Board to build for (a directory under boards/)")
set(KW_CPU "" CACHE STRING "CPU kind of include/kw/cpu_kind.h; empty: the board's default")
option(KW_ALLOW_PLACEHOLDER "Build for boards that describe TEMPORARY placeholder hardware" ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)       # for editors (kw compdb) and for kwbuild.py, which parses them without a GCC
include(${KW_ROOT}/cmake/python.cmake)          # KW_PYTHON
include(${KW_ROOT}/cmake/fixed_setting.cmake)
kw_fixed_setting(KW_BOARD CHECK_ONLY)

include(${KW_ROOT}/cmake/profile/small.cmake)   # KW_PROFILE_SMALL
include(${KW_ROOT}/cmake/profile/test.cmake)    # KW_PROFILE_TEST
include(${KW_ROOT}/cmake/profile/field.cmake)   # KW_PROFILE_FIELD
include(${KW_ROOT}/cmake/kw_chain.cmake)
kw_read_chain(board BOARD "${KW_BOARD}")
kw_read_chain(soc SOC "${KW_SOC}")
kw_chain_check()                     # KW_CHAIN_USES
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
if("${CMAKE_TOOLCHAIN_FILE}" STREQUAL "$ENV{CMAKE_TOOLCHAIN_FILE}")
  unset(CMAKE_TOOLCHAIN_FILE CACHE)
  unset(CMAKE_TOOLCHAIN_FILE)
endif()
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  set(CMAKE_TOOLCHAIN_FILE ${KW_ROOT}/cmake/toolchain/${KW_TOOLCHAIN}.cmake)
  # project() reads it, too, but after an error in there (no compiler) it goes
  # on to complain about the build program.
  include(${CMAKE_TOOLCHAIN_FILE})
endif()

# Every optimisation, debug and link flag is written in this tree: CMake must not add CFLAGS and LDFLAGS
# of the shell, nor the flags of CMAKE_BUILD_TYPE. An explicit -DCMAKE_C_FLAGS=... is taken over by kw_tree.cmake.
unset(ENV{CFLAGS})
unset(ENV{ASMFLAGS})
unset(ENV{LDFLAGS})
