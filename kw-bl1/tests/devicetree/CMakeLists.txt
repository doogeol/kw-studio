# The devicetrees of all boards, in the build of the build machine: each one goes through the preprocessor and the generator, so
# a mistake in any of them shows without a cross compiler. test_derived.py looks at the results in trees/<name>/: a tree for
# every board, and <board>.clkc for two boards whose chips differ only in a device that neither board uses.
file(GLOB files CONFIGURE_DEPENDS RELATIVE ${KW_BL1_DIR}/boards ${KW_BL1_DIR}/boards/*/board.cmake)
set(trees ${CMAKE_CURRENT_BINARY_DIR}/trees)
foreach(file IN LISTS files)
  get_filename_component(board ${file} DIRECTORY)
  kw_chain(T ${board})
  kw_dts(T ${trees}/${board})
endforeach()
foreach(board ref_m0 ref_m0_r2)
  kw_chain(T ${board})
  kw_dts(T ${trees}/${board}.clkc OVERLAYS ${KW_BL1_DIR}/tests/tools/dt/clkc.overlay)
endforeach()
add_test(NAME devicetree.derived COMMAND ${KW_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_derived.py ${trees})
set_tests_properties(devicetree.derived PROPERTIES TIMEOUT 900)
