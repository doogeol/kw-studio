# Tests of the machine code: bl1.elf of this build on the project's own Cortex-M0 emulator (scripts/kwemu). The top-level
# file includes this one in a build for a target; for another CPU than the Cortex-M0 there is nothing to run.
# A time-out only ends a test that hangs. It is wall-clock time, so it is far above the seconds a test needs.
# 이 빌드의 bl1.elf를 프로젝트 자체 Cortex-M0 에뮬레이터(scripts/kwemu)에서 실행해 기계어를 테스트한다. 대상 보드용으로 빌드하면
# 최상위 파일이 이 파일을 포함한다. Cortex-M0 이외의 CPU에서는 실행할 것이 없다. 타임아웃은 멈춘 테스트만 종료한다. 실제 경과
# 시간을 재므로 테스트에 필요한 몇 초보다 훨씬 길게 잡는다.
if(NOT KW_CPU STREQUAL "cortex-m0")
  return()
endif()

# The numbers of the board for the tests, from the same headers as the code.
# 코드와 같은 헤더에서 가져온 테스트용 보드 수치
add_custom_command(OUTPUT config.txt
  COMMAND ${KW_CPP} -MD -MT config.txt -MF config.d ${CMAKE_CURRENT_SOURCE_DIR}/config.in -o config.txt
  DEPENDS config.in ${KW_DT_LEVELS} DEPFILE config.d VERBATIM)
add_custom_target(emu_config ALL DEPENDS config.txt)

add_test(NAME sim.kwemu COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_kwemu.py)
foreach(name start waits)
  add_test(NAME sim.${name} COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_${name}.py
    ${CMAKE_BINARY_DIR} ${CMAKE_CURRENT_BINARY_DIR}/config.txt ${KW_BOARD})
endforeach()
set_tests_properties(sim.kwemu sim.start sim.waits PROPERTIES TIMEOUT 900)
