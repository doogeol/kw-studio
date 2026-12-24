# Tests of the programs in tools/. The checks are tested with planted violations: a check that never fails is no check.

# The programs that people start, without a compiler: in every build.
add_test(NAME tools.programs COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_programs.py")
set_tests_properties(tools.programs PROPERTIES TIMEOUT 300)

# The checks of machine code need the cross compiler and a finished ROM: in the builds of a ROM.
if(CMAKE_TOOLCHAIN_FILE AND KW_ARCH STREQUAL "arm")
    add_test(NAME tools.build_checks
        COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_build_checks.py" --build "${PROJECT_BINARY_DIR}"
                --cc "${CMAKE_C_COMPILER}" --objdump "${CMAKE_OBJDUMP}")
endif()

# These two build ROMs of their own, so once is enough: in the build of the host tests. Without the cross compiler ctest
# reports them as skipped. The label "alone" lets the copy leave out the test that made it.
if(NOT CMAKE_TOOLCHAIN_FILE)
    add_test(NAME tools.freeze COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_freeze.py" kwc1 kwb1)
    add_test(NAME tools.alone COMMAND ${KW_PYTHON} "${PROJECT_SOURCE_DIR}/tools/check_alone.py")
    set_tests_properties(tools.freeze tools.alone PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 3000)
    set_tests_properties(tools.alone PROPERTIES LABELS alone)
endif()
