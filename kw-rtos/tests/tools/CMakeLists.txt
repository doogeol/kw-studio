# Unit tests of scripts/ and the cases of the build system. Label tool: target check-tools. A case that needs arm-none-eabi-gcc is skipped when there
# is none; a file that can do nothing without it ends with exit status 77.
# scripts/의 단위 테스트와 빌드 시스템 사례다. tool 레이블과 check-tools 대상을 쓴다. arm-none-eabi-gcc가 없으면 필요한 사례를
# 건너뛰고, 그 컴파일러 없이는 할 일이 없는 파일은 상태 77로 종료한다.
# Each generator runs the entire build-system suite. Give each a separate CTest result and the usual time limit.
# 생성기마다 빌드 시스템 시험 전체를 실행한다. CTest가 결과와 제한 시간을 생성기별로 관리하도록 나눈다.
find_program(kw_test_make make PATHS ENV PATH NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH NO_CACHE)
find_program(kw_test_ninja ninja PATHS ENV PATH NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH NO_CACHE)
set(kw_system_tests tool.build_system)
file(GLOB kw_files RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/test_*.py)
foreach(file ${kw_files})
  string(REGEX REPLACE "^test_(.*)[.]py$" "\\1" name ${file})
  if(name STREQUAL "build_system" AND kw_test_make AND kw_test_ninja)
    set(kw_system_tests tool.build_system.make tool.build_system.ninja)
    add_test(NAME tool.build_system.make COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/${file} -k "*Make.*")
    add_test(NAME tool.build_system.ninja COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/${file} -k "*Ninja.*")
    set_tests_properties(${kw_system_tests} PROPERTIES LABELS tool SKIP_RETURN_CODE 77)
    continue()
  endif()
  add_test(NAME tool.${name} COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/${file})
  set_tests_properties(tool.${name} PROPERTIES LABELS tool TIMEOUT 600 SKIP_RETURN_CODE 77)
endforeach()
# They configure and build copies of the tree with two jobs, once per generator: a few minutes each on an idle machine,
# more than an hour on one that is busy or pauses them: the limit is for a case that hangs.
# 생성기마다 트리 사본을 두 작업으로 구성하고 빌드한다. 한가한 머신에서는 각각 몇 분이지만 바쁘거나 일시 정지되면 한 시간 넘게
# 걸린다. 제한 시간은 멈춰 버린 사례에 대비한 것이다.
set_tests_properties(${kw_system_tests} tool.build_devicetree tool.build_derived tool.build_image_file tool.build_exports
                     tool.kw_boards tool.kw_cli tool.heap_boards
                     tool.map tool.docs tool.app_outside tool.incremental tool.zero_cost tool.new tool.port_boards
                     PROPERTIES TIMEOUT 7200 PROCESSORS 2)
set_tests_properties(tool.build_modules PROPERTIES TIMEOUT 7200 PROCESSORS 2)

# Every layer of the storage guards has a test that runs without it. The list of tests is that of this build tree; `--run` runs them.
# 저장장치 보호 계층마다 그 계층을 빼고 실행하는 테스트가 있다. 목록은 이 빌드 트리의 테스트이며 --run으로 실행한다.
if(KW_ARCH STREQUAL "sim")
  add_test(NAME tool.guard_mutants COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/guard_mutants.py ${CMAKE_BINARY_DIR})
  set_tests_properties(tool.guard_mutants PROPERTIES LABELS tool)
endif()

# Source rules on the real tree, all of them.
# 실제 트리에서 모든 소스 규칙을 검사한다.
add_test(NAME tool.sources COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwcheck.py sources ${KW_ROOT})
# The rules for driver sources that a tool can check: every driver, and the synthetic one that shows them all.
# 도구로 검사할 수 있는 드라이버 소스 규칙이다. 모든 드라이버와 규칙 전체를 보여 주는 가상 드라이버를 검사한다.
add_test(NAME tool.driver_rules COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwdtgen.py lint -b ${KW_ROOT}/dts/bindings
         -b ${KW_ROOT}/tests/drivers/core/bindings --source-dir ${KW_ROOT}
         ${KW_ROOT}/drivers ${KW_ROOT}/tests/drivers/core/regtest_drv.c)

# No CHECK() of the baseline may get lost.
# 기준 목록의 CHECK()가 하나라도 빠지면 안 된다.
file(GLOB_RECURSE kw_files CONFIGURE_DEPENDS ${KW_ROOT}/tests/harness/*.c ${KW_ROOT}/tests/kernel/*.c
     ${KW_ROOT}/tests/subsys/*.c ${KW_ROOT}/tests/drivers/*.c ${KW_ROOT}/tests/boot/*.c ${KW_ROOT}/tests/lib/*.c)
add_test(NAME tool.check_inventory COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwcheck.py inventory
         --baseline ${KW_ROOT}/tests/check-inventory.tsv --renames ${KW_ROOT}/tests/check-inventory.renames
         --removed ${KW_ROOT}/tests/check-inventory.removed ${kw_files})
set_tests_properties(tool.sources tool.driver_rules tool.check_inventory PROPERTIES LABELS tool)
