# Tests of the packing script, of the devicetree generator and of the build checks: Python only, so they run in every build.
# A build for a target also tests what it produced.
# A time-out only ends a test that hangs. It is wall-clock time, so it is far above the seconds a test needs: the machine may be
# busy with other work.
# 패키징 스크립트, devicetree 생성기, 빌드 검사 기능의 테스트다. Python만 쓰므로 모든 빌드에서 실행한다. 대상 보드용 빌드에서는
# 결과물도 시험한다. 타임아웃은 멈춘 테스트만 종료한다. 머신이 다른 작업으로 바쁠 수 있고 실제 경과 시간을 재므로 필요한 몇 초보다
# 훨씬 길게 잡는다.
add_test(NAME tools.bl1img COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_bl1img.py)
add_test(NAME tools.checks COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_checks.py ${CMAKE_COMMAND})
add_test(NAME tools.kwdtgen COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_kwdtgen.py ${CMAKE_C_COMPILER})
add_test(NAME tools.tree COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_tree.py)
add_test(NAME tools.paths COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_alone.py)
add_test(NAME tools.static COMMAND ${KW_PYTHON} ${KW_BL1_DIR}/scripts/check_alone.py --static)
set_tests_properties(tools.bl1img tools.checks tools.kwdtgen tools.tree tools.paths tools.static PROPERTIES TIMEOUT 900)

if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
  set(handle_gen ${KW_GEN})
else()
  set(handle_gen ${CMAKE_BINARY_DIR}/tests/gen_host_dw)
endif()
add_test(NAME tools.handles COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_handles.py
  --cc ${CMAKE_C_COMPILER} --gen ${handle_gen})
set_tests_properties(tools.handles PROPERTIES TIMEOUT 900)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
  add_test(NAME tools.board_main COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_board_main.py)
  set_tests_properties(tools.board_main PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # Builds BL1 in changed copies of this folder, with the generator of this build.
  # 이 폴더를 복사해 수정한 뒤 이번 빌드의 생성기로 BL1을 빌드한다.
  add_test(NAME tools.variants COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_variants.py ${CMAKE_COMMAND} ${CMAKE_GENERATOR})
  set_tests_properties(tools.variants PROPERTIES TIMEOUT 7200)
  # A copy of this folder alone builds and passes "host" and "ref_m0". Takes longer than all other tests together;
  # leave it out with "ctest -LE alone".
  # 이 폴더만 복사해도 "host"와 "ref_m0"을 빌드하고 통과한다. 다른 모든 테스트를 합친 것보다 오래 걸리므로 "ctest -LE alone"으로
  # 제외할 수 있다.
  add_test(NAME tools.alone COMMAND ${KW_PYTHON} ${KW_BL1_DIR}/scripts/check_alone.py)
  set_tests_properties(tools.alone PROPERTIES LABELS alone TIMEOUT 14400)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
  # The driver of the clock controller, built once for the reference chip and once for its silicon revision: the same source
  # has to see the erratum of the revision. An overlay puts the controller to use, which no board of these chips does.
  # 클록 컨트롤러 드라이버를 참조 칩용으로 한 번, 해당 실리콘 리비전용으로 한 번 빌드한다. 같은 소스가 리비전의 정오표 항목을
  # 인식해야 한다. 이 칩들의 보드는 모두 컨트롤러를 쓰지 않으므로 오버레이로 활성화한다.
  foreach(soc kwref_arm kwref_arm_r1)
    kw_chain(${soc} ref_m0 ${soc})
    set(gen ${CMAKE_CURRENT_BINARY_DIR}/${soc})
    kw_dts(${soc} ${gen} OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/dt/clkc.overlay)
    set(${soc}_CPU ${KW_CPU})                   # the CPU of this build, so one compiler configuration is enough
                                                # 이 빌드의 CPU를 쓰므로 컴파일러 설정 하나면 충분하다.
    set(${soc}_ARCH ${KW_ARCH})
    add_library(clkc_${soc} OBJECT ${KW_BL1_DIR}/drivers/clock/clkc.c)
    kw_compile_flags(clkc_${soc} ${soc} ${gen})
    set_property(SOURCE ${KW_BL1_DIR}/drivers/clock/clkc.c APPEND PROPERTY OBJECT_DEPENDS ${${soc}_DT_LEVELS})
  endforeach()
  add_test(NAME tools.build COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_build.py ${CMAKE_BINARY_DIR}
    $<TARGET_OBJECTS:clkc_kwref_arm> $<TARGET_OBJECTS:clkc_kwref_arm_r1>)
  set_tests_properties(tools.build PROPERTIES TIMEOUT 900)
  if(KW_ARCH STREQUAL "arm")
    add_test(NAME tools.compiler_version COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_compiler_version.py
      --cc ${CMAKE_C_COMPILER} --cmake ${CMAKE_COMMAND} --generator ${CMAKE_GENERATOR} --board ${KW_BOARD})
    set_tests_properties(tools.compiler_version PROPERTIES TIMEOUT 900)
  endif()
  if(KW_CPU STREQUAL "cortex-m0")               # the other CPUs have no emulator tests, so not the whole list
                                                # 다른 CPU에는 에뮬레이터 테스트가 없어 전체 목록을 쓰지 않는다.
    add_test(NAME tools.inventory COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_inventory.py ${CMAKE_CTEST_COMMAND}
      ${CMAKE_BINARY_DIR} target)
    set_tests_properties(tools.inventory PROPERTIES TIMEOUT 900)
  endif()
endif()
