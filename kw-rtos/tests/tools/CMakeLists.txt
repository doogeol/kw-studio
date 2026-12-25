# Unit tests of scripts/ and the cases of the build system. Label tool: target check-tools. A case that needs arm-none-eabi-gcc is skipped when there
# is none; a file that can do nothing without it ends with exit status 77.
file(GLOB kw_files RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/test_*.py)
foreach(file ${kw_files})
  string(REGEX REPLACE "^test_(.*)[.]py$" "\\1" name ${file})
  add_test(NAME tool.${name} COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/${file})
  set_tests_properties(tool.${name} PROPERTIES LABELS tool TIMEOUT 600 SKIP_RETURN_CODE 77)
endforeach()
# They configure and build copies of the tree with two jobs, once per generator: a few minutes each on an idle machine,
# more than an hour on one that is busy or pauses them: the limit is for a case that hangs.
set_tests_properties(tool.build_system tool.build_devicetree tool.build_derived tool.build_image_file tool.build_exports
                     tool.kw_boards tool.kw_cli tool.heap_boards
                     tool.map tool.docs tool.app_outside tool.incremental tool.zero_cost tool.new tool.port_boards
                     PROPERTIES TIMEOUT 7200 PROCESSORS 2)
set_tests_properties(tool.build_modules PROPERTIES TIMEOUT 7200 PROCESSORS 2)

# Every layer of the storage guards has a test that runs without it. The list of tests is that of this build tree; `--run` runs them.
if(KW_ARCH STREQUAL "sim")
  add_test(NAME tool.guard_mutants COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/guard_mutants.py ${CMAKE_BINARY_DIR})
  set_tests_properties(tool.guard_mutants PROPERTIES LABELS tool)
endif()

# Source rules on the real tree, all of them.
add_test(NAME tool.sources COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwcheck.py sources ${KW_ROOT})
# The rules for driver sources that a tool can check: every driver, and the synthetic one that shows them all.
add_test(NAME tool.driver_rules COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwdtgen.py lint -b ${KW_ROOT}/dts/bindings
         -b ${KW_ROOT}/tests/drivers/core/bindings --source-dir ${KW_ROOT}
         ${KW_ROOT}/drivers ${KW_ROOT}/tests/drivers/core/regtest_drv.c)

# No CHECK() of the baseline may get lost.
file(GLOB_RECURSE kw_files CONFIGURE_DEPENDS ${KW_ROOT}/tests/harness/*.c ${KW_ROOT}/tests/kernel/*.c
     ${KW_ROOT}/tests/subsys/*.c ${KW_ROOT}/tests/drivers/*.c ${KW_ROOT}/tests/boot/*.c ${KW_ROOT}/tests/lib/*.c)
add_test(NAME tool.check_inventory COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwcheck.py inventory
         --baseline ${KW_ROOT}/tests/check-inventory.tsv --renames ${KW_ROOT}/tests/check-inventory.renames
         --removed ${KW_ROOT}/tests/check-inventory.removed ${kw_files})
set_tests_properties(tool.sources tool.driver_rules tool.check_inventory PROPERTIES LABELS tool)
