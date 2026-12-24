include(${KW_ROOT}/cmake/subdirs.cmake)
kw_add_subdirectories(SKIP qemu)               # that one is for other boards: the top-level file adds it

# check-emu: the CTest tests with the label emu of this tree.
add_custom_target(check-emu
  COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${CMAKE_BINARY_DIR} -L "^emu$" --no-tests=error --output-on-failure
  USES_TERMINAL VERBATIM)
get_property(images GLOBAL PROPERTY KW_IMAGES)
get_property(more GLOBAL PROPERTY KW_EMU_TARGETS)      # what a test needs besides images
add_dependencies(check-emu ${images} ${more})
