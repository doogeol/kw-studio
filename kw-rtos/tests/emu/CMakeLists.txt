# The simulator's own validation suite. Two workers at most: it also measures time.
add_test(NAME emu.self COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/run_all.py --quick -j 2
         --out ${CMAKE_BINARY_DIR}/emu-self)
set_tests_properties(emu.self PROPERTIES LABELS emu-self TIMEOUT 1200 RESOURCE_LOCK kw_host PROCESSORS 2)
