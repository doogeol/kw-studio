kw_add_host_test(module SOURCES test_module.c ${KW_TEST_POOL})

# scripts/kwmod.py. Part of target check-tools; without arm-none-eabi-gcc only the RISC-V and file cases run.
add_test(NAME module.tool COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_kwmod.py)
set_tests_properties(module.tool PROPERTIES LABELS tool TIMEOUT 600)
