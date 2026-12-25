# Tests of the packing script, of the devicetree generator and of the build checks: Python only, so they run in every build.
# A build for a target also tests what it produced.
# A time-out only ends a test that hangs. It is wall-clock time, so it is far above the seconds a test needs: the machine may be
# busy with other work.
add_test(NAME tools.bl1img COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_bl1img.py)
add_test(NAME tools.checks COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_checks.py ${CMAKE_COMMAND})
add_test(NAME tools.kwdtgen COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_kwdtgen.py ${CMAKE_C_COMPILER})
add_test(NAME tools.tree COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_tree.py)
add_test(NAME tools.paths COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_alone.py)
add_test(NAME tools.static COMMAND ${KW_PYTHON} ${KW_BL1_DIR}/scripts/check_alone.py --static)
set_tests_properties(tools.bl1img tools.checks tools.kwdtgen tools.tree tools.paths tools.static PROPERTIES TIMEOUT 900)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
  # Builds BL1 in changed copies of this folder, with the generator of this build.
  add_test(NAME tools.variants COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_variants.py ${CMAKE_COMMAND} ${CMAKE_GENERATOR})
  set_tests_properties(tools.variants PROPERTIES TIMEOUT 7200)
  # A copy of this folder alone builds and passes "host" and "ref_m0". Takes longer than all other tests together;
  # leave it out with "ctest -LE alone".
  add_test(NAME tools.alone COMMAND ${KW_PYTHON} ${KW_BL1_DIR}/scripts/check_alone.py)
  set_tests_properties(tools.alone PROPERTIES LABELS alone TIMEOUT 14400)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
  # The driver of the clock controller, built once for the reference chip and once for its silicon revision: the same source
  # has to see the erratum of the revision. An overlay puts the controller to use, which no board of these chips does.
  foreach(soc kwref_arm kwref_arm_r1)
    kw_chain(${soc} ref_m0 ${soc})
    set(gen ${CMAKE_CURRENT_BINARY_DIR}/${soc})
    kw_dts(${soc} ${gen} OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/dt/clkc.overlay)
    set(${soc}_CPU ${KW_CPU})                   # the CPU of this build, so one compiler configuration is enough
    set(${soc}_ARCH ${KW_ARCH})
    add_library(clkc_${soc} OBJECT ${KW_BL1_DIR}/drivers/clock/clkc.c)
    kw_compile_flags(clkc_${soc} ${soc} ${gen})
    set_property(SOURCE ${KW_BL1_DIR}/drivers/clock/clkc.c APPEND PROPERTY OBJECT_DEPENDS ${${soc}_DT_LEVELS})
  endforeach()
  add_test(NAME tools.build COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_build.py ${CMAKE_BINARY_DIR}
    $<TARGET_OBJECTS:clkc_kwref_arm> $<TARGET_OBJECTS:clkc_kwref_arm_r1>)
  set_tests_properties(tools.build PROPERTIES TIMEOUT 900)
  if(KW_ARCH STREQUAL "arm")
    add_test(NAME tools.compiler_version COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_compiler_version.py
      --cc ${CMAKE_C_COMPILER} --cmake ${CMAKE_COMMAND} --generator ${CMAKE_GENERATOR} --board ${KW_BOARD})
    set_tests_properties(tools.compiler_version PROPERTIES TIMEOUT 900)
  endif()
  if(KW_CPU STREQUAL "cortex-m0")               # the other CPUs have no emulator tests, so not the whole list
    add_test(NAME tools.inventory COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_inventory.py ${CMAKE_CTEST_COMMAND}
      ${CMAKE_BINARY_DIR} target)
    set_tests_properties(tools.inventory PROPERTIES TIMEOUT 900)
  endif()
endif()
