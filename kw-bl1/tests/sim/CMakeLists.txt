# Tests of the machine code: bl1.elf of this build on the project's own Cortex-M0 simulator (tests/m0sim). The top-level
# file includes this one in a build for a target; for another CPU than the Cortex-M0 there is nothing to run.
if(NOT KW_CPU STREQUAL "cortex-m0")
  return()
endif()

# The numbers of chip and board for the tests, from the same headers as the code.
add_custom_command(OUTPUT config.txt
  COMMAND ${KW_CPP} -MD -MT config.txt -MF config.d ${CMAKE_CURRENT_SOURCE_DIR}/config.in -o config.txt
  DEPENDS config.in DEPFILE config.d VERBATIM)
add_custom_target(sim_config ALL DEPENDS config.txt)

add_test(NAME sim.m0sim COMMAND ${KW_PYTHON} ${KW_BL1_DIR}/tests/m0sim/test_m0sim.py)
foreach(name start waits)
  add_test(NAME sim.${name} COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_${name}.py
    ${CMAKE_BINARY_DIR} ${CMAKE_CURRENT_BINARY_DIR}/config.txt ${KW_EMMC_HOST})
endforeach()
set_tests_properties(sim.m0sim sim.start sim.waits PROPERTIES TIMEOUT 300)
