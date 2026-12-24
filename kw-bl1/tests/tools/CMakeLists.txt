# Tests of the packing script and of the build checks: Python only, so they run in every build. A build for a target
# also tests what it produced.
add_test(NAME tools.bl1img COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_bl1img.py)
add_test(NAME tools.checks COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_checks.py ${CMAKE_COMMAND})
add_test(NAME tools.paths COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_alone.py)
add_test(NAME tools.static COMMAND ${KW_PYTHON} ${KW_BL1_DIR}/tools/check_alone.py --static)
set_tests_properties(tools.bl1img tools.checks tools.paths tools.static PROPERTIES TIMEOUT 120)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
  # Builds BL1 in changed copies of this folder, with the generator of this build.
  add_test(NAME tools.variants COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_variants.py ${CMAKE_COMMAND} ${CMAKE_GENERATOR})
  set_tests_properties(tools.variants PROPERTIES TIMEOUT 600)
  # A copy of this folder alone builds and passes "host" and "m0-dw". Takes longer than all other tests together;
  # leave it out with "ctest -LE alone".
  add_test(NAME tools.alone COMMAND ${KW_PYTHON} ${KW_BL1_DIR}/tools/check_alone.py)
  set_tests_properties(tools.alone PROPERTIES LABELS alone TIMEOUT 3600)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
  # The same source of the base chip, built once for the base and once for its silicon revision.
  foreach(chip kwc1 kwc1_r1)
    kw_config(${chip} ${chip} kwb1)
    set(${chip}_CPU ${KW_CPU})                  # the CPU of this build, so one compiler configuration is enough
    set(${chip}_ARCH ${KW_ARCH})
    add_library(clock_${chip} OBJECT ${KW_BL1_DIR}/chips/kwc1/clock.c)
    kw_compile_flags(clock_${chip} ${chip})
  endforeach()
  add_test(NAME tools.build COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_build.py ${CMAKE_BINARY_DIR}
    $<TARGET_OBJECTS:clock_kwc1> $<TARGET_OBJECTS:clock_kwc1_r1>)
  set_tests_properties(tools.build PROPERTIES TIMEOUT 60)
endif()
