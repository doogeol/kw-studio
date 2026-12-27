include(${KW_ROOT}/cmake/subdirs.cmake)
kw_add_subdirectories(SKIP qemu)               # that one is for other boards: the top-level file adds it
                                               # 다른 보드용이므로 최상위 파일에서 추가한다

# check-emu: the CTest tests with the label emu of this tree.
# check-emu는 이 트리에서 emu 레이블이 붙은 CTest 테스트다.
add_custom_target(check-emu
  COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${CMAKE_BINARY_DIR} -L "^emu$" --no-tests=error --output-on-failure
  USES_TERMINAL VERBATIM)
get_property(images GLOBAL PROPERTY KW_IMAGES)
get_property(more GLOBAL PROPERTY KW_EMU_TARGETS)      # what a test needs besides images
                                                       # 이미지 외에 테스트에 필요한 것
add_dependencies(check-emu ${images} ${more})
