# Devicetree tests, in the build for this computer: the trees of all boards, also of those whose compiler is missing here. The
# directories of the generated files are named after the boards.
file(GLOB files CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/boards/*/board.cmake")
foreach(file IN LISTS files)
    get_filename_component(board "${file}" DIRECTORY)
    get_filename_component(board "${board}" NAME)
    kw_chain(TREE "${board}")
    kw_dts(TREE "${CMAKE_CURRENT_BINARY_DIR}/${board}")
endforeach()
add_test(NAME devicetree.derived
    COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_derived.py" "${CMAKE_CURRENT_BINARY_DIR}")
