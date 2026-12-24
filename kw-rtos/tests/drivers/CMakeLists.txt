# Every directory with a CMakeLists.txt. The one of a class, tests/drivers/<class>/, runs the *.cmake files beside it: a
# driver, a suite or a derived description brings a file of its own with its kw_add_host_test() lines.
include(${KW_ROOT}/cmake/subdirs.cmake)
kw_add_subdirectories()
