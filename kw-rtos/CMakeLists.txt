# kw-rtos build. One build tree = one board = one CPU = one toolchain.
# kw-rtos 빌드다. 빌드 트리 하나에 보드 하나, CPU 하나, 툴체인 하나를 쓴다.
#
#   cmake -S . -B build/host -G Ninja                       board "sim": the host tests
#   cmake --build build/host --target check                 build and run them
#   cmake -S . -B build/ref_m3 -G Ninja -DKW_BOARD=ref_m3   images and modules of a board
#   python3 scripts/kwbuild.py --boards all                 every board, one table
# cmake -S . -B build/host -G Ninja로 호스트 테스트용 "sim" 보드를 설정하고 cmake --build build/host --target check로 빌드해
# 실행한다. cmake -S . -B build/ref_m3 -G Ninja -DKW_BOARD=ref_m3은 보드의 이미지와 모듈을 설정한다. python3 scripts/kwbuild.py
# --boards all은 모든 보드를 한 표로 보여 준다.
#
# The host tree also has targets that drive the trees of the boards (cmake/nested.cmake). An application outside this tree
# uses the same two halves through cmake/KwRtosConfig.cmake; what stands here besides them is for this tree only.
# 호스트 트리에는 보드별 트리를 제어하는 타깃도 있다(cmake/nested.cmake). 외부 애플리케이션도 cmake/KwRtosConfig.cmake를 통해 같은
# 두 부분을 쓴다. 나머지는 이 트리 전용이다.

cmake_minimum_required(VERSION 3.21)

set(KW_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
include(cmake/kw_pre.cmake)          # board, chip, CPU, toolchain file
                                     # 보드, 칩, CPU, 툴체인 파일
project(kw_rtos LANGUAGES C ASM)
include(cmake/kw_tree.cmake)         # flags, options, components, kw_add_image() and its kin
                                     # 플래그, 옵션, 컴포넌트, kw_add_image()와 관련 함수

if(KW_ARCH STREQUAL "sim")
  add_subdirectory(tests)
  include(cmake/nested.cmake)        # targets that build the trees of the boards
                                     # 보드별 트리를 빌드하는 타깃
else()
  add_subdirectory(samples)
  if(KW_RUNNER_RUN MATCHES "run_qemu_smp[.]py")
    add_subdirectory(tests/target/qemu_smp)      # the same chip on a patched QEMU, 16 cores
                                                 # 패치한 QEMU의 같은 칩, 코어 16개
  elseif("emu_m0" IN_LIST KW_SOC_CHAIN)
    add_subdirectory(tests/target)   # test firmware that runs on scripts/kwemu
                                     # scripts/kwemu에서 실행하는 테스트 펌웨어
  endif()
  if(KW_RUNNER_RUN MATCHES "^qemu-system-arm ")
    add_subdirectory(tests/target/qemu)
  endif()
  # The conformance images of a port, for every board, and the examples of the documentation, which the host tree has by
  # tests/. A copy of the tree may lack them.
  # 모든 보드의 포트 적합성 검사용 이미지와 문서 예제다. 호스트 트리에는 tests/를 통해 포함된다. 트리 사본에는 없을 수도 있다.
  foreach(kw_dir port doc)
    file(GLOB kw_files CONFIGURE_DEPENDS ${KW_ROOT}/tests/${kw_dir}/CMakeLists.txt)
    if(kw_files)
      add_subdirectory(tests/${kw_dir})
    endif()
  endforeach()
endif()
add_subdirectory(tests/build)        # compile-only sets of configurations that broke before
                                     # 이전에 문제가 났던 설정을 컴파일만 하는 묶음

kw_finish()
