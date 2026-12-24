# The simulator's own validation suite. Two workers at most: it also measures time.
add_test(NAME emu.self COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/run_all.py --quick -j 2
         --out ${CMAKE_BINARY_DIR}/emu-self)
set_tests_properties(emu.self PROPERTIES LABELS emu-self TIMEOUT 1200 RESOURCE_LOCK kw_host PROCESSORS 2)

# The driver core and a driver as Cortex-M0 code on the simulator, with the C models of tests/models as the hardware.
add_test(NAME emu.drv_core COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_drv_m0.py --out ${CMAKE_BINARY_DIR}/emu-drv)
set_tests_properties(emu.drv_core PROPERTIES LABELS emu TIMEOUT 300 SKIP_RETURN_CODE 77)

# The RISC-V port, for which there is no simulator: its C files in the front end of clang, its assembly text interpreted.
add_test(NAME emu.riscv COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_riscv.py)
set_tests_properties(emu.riscv PROPERTIES LABELS emu TIMEOUT 600 SKIP_RETURN_CODE 77)
