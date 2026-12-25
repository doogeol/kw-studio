# Tests of the programs in scripts/. The checks are tested with planted violations: a check that never fails is no check.

# The programs that people start, and the text of the RISC-V draft, without a compiler: in every build.
add_test(NAME tools.programs COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_programs.py")
set_tests_properties(tools.programs PROPERTIES TIMEOUT 3000 ENVIRONMENT "KW_CMAKE=${CMAKE_COMMAND}")

# The devicetree generator, with the preprocessor of this build; the places of the files and the names of the test cases.
add_test(NAME tools.kwdtgen COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_kwdtgen.py" --cc "${CMAKE_C_COMPILER}")
set(name host)
if(CMAKE_TOOLCHAIN_FILE)
    set(name "${KW_BOARD}")
endif()
add_test(NAME tools.tree COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_tree.py" --build "${PROJECT_BINARY_DIR}"
    --name "${name}" --ctest "${CMAKE_CTEST_COMMAND}")

# The checks of machine code need the cross compiler and a finished ROM: in the builds of a ROM.
if(CMAKE_TOOLCHAIN_FILE AND KW_ARCH STREQUAL "arm")
    add_test(NAME tools.build_checks
        COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_build_checks.py" --build "${PROJECT_BINARY_DIR}"
                --cc "${CMAKE_C_COMPILER}" --objdump "${CMAKE_OBJDUMP}")
    add_test(NAME tools.compiler_version
        COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_compiler_version.py" --cc "${CMAKE_C_COMPILER}"
                --cmake "${CMAKE_COMMAND}" --generator "${CMAKE_GENERATOR}" --board "${KW_BOARD}")
    set_tests_properties(tools.compiler_version PROPERTIES TIMEOUT 3000)
endif()

# These three build ROMs of their own, so once is enough: in the build of the host tests. Without the cross compiler ctest
# reports them as skipped. The label "alone" lets the copy leave out the test that made it.
if(NOT CMAKE_TOOLCHAIN_FILE)
    add_test(NAME tools.freeze COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_freeze.py" ref_m0)
    add_test(NAME tools.later_files COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_later_files.py")
    add_test(NAME tools.alone COMMAND ${KW_PYTHON} "${PROJECT_SOURCE_DIR}/scripts/check_alone.py")
    set_tests_properties(tools.freeze tools.later_files tools.alone PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 14400)  # wall clock
    set_tests_properties(tools.alone PROPERTIES LABELS alone)
endif()
