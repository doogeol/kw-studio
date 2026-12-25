# kw-rtos build. One build tree = one board = one CPU = one toolchain.
#
#   cmake -S . -B build/host -G Ninja                       board "sim": the host tests
#   cmake --build build/host --target check                 build and run them
#   cmake -S . -B build/ref_m3 -G Ninja -DKW_BOARD=ref_m3   images and modules of a board
#   python3 scripts/kwbuild.py --boards all                 every board, one table
#
# The host tree also has targets that drive the trees of the boards (cmake/nested.cmake). An application outside this tree
# uses the same two halves through cmake/KwRtosConfig.cmake; what stands here besides them is for this tree only.

cmake_minimum_required(VERSION 3.21)

set(KW_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
include(cmake/kw_pre.cmake)          # board, chip, CPU, toolchain file
project(kw_rtos LANGUAGES C ASM)
include(cmake/kw_tree.cmake)         # flags, options, components, kw_add_image() and its kin

if(KW_ARCH STREQUAL "sim")
  add_subdirectory(tests)
  include(cmake/nested.cmake)        # targets that build the trees of the boards
else()
  add_subdirectory(samples)
  if("emu_m0" IN_LIST KW_SOC_CHAIN)
    add_subdirectory(tests/target)   # test firmware that runs on scripts/kwemu
  endif()
  if("mps2" IN_LIST KW_SOC_CHAIN)
    add_subdirectory(tests/target/qemu)
  endif()
  file(GLOB kw_files CONFIGURE_DEPENDS ${KW_ROOT}/tests/port/CMakeLists.txt)
  if(kw_files)
    add_subdirectory(tests/port)     # the conformance images of a port, for every board
  endif()
  add_subdirectory(tests/doc)        # the examples of the documentation; the host tree has them by tests/
endif()
add_subdirectory(tests/build)        # compile-only sets of configurations that broke before

kw_finish()
