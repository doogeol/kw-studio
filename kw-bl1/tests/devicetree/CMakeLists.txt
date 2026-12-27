# The devicetrees of all boards, in the build of the build machine: each one goes through the preprocessor and the generator, so
# a mistake in any of them shows without a cross compiler. test_derived.py looks at the results in trees/<name>/: a tree for
# every board, and <board>.clkc for two boards whose chips differ only in a device that neither board uses.
# 빌드 머신용 빌드에서 모든 보드의 devicetree를 각각 전처리기와 생성기에 통과시켜 크로스 컴파일러 없이도 오류를 찾는다.
# test_derived.py는 trees/<name>/에서 결과를 확인한다. 보드마다 트리 하나를 만들고 두 보드가 모두 쓰지 않는 장치 하나만 칩에서
# 다른 경우 두 보드의 <board>.clkc도 만든다.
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
