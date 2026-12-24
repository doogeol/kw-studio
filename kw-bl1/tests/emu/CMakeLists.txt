# Tests of the machine code: bl1.elf of this build on the project's own Cortex-M0 emulator (scripts/kwemu). The top-level
# file includes this one in a build for a target; for another CPU than the Cortex-M0 there is nothing to run.
# A time-out only ends a test that hangs. It is wall-clock time, so it is far above the seconds a test needs.
if(NOT KW_CPU STREQUAL "cortex-m0")
  return()
endif()

# The numbers of the board for the tests, from the same headers as the code.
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
