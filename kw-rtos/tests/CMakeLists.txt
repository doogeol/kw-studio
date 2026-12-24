# Host tree: the host tests of every area, the tests of the Python tools, the simulator's own suite.
include(${KW_ROOT}/cmake/subdirs.cmake)
kw_add_subdirectories(SKIP build target)      # these two are added by the top-level file
kw_test_targets()
