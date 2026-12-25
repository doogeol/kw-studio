# Every directory with a CMakeLists.txt. The one of a class, tests/drivers/<class>/, runs the *.cmake files beside it: a
# driver, a suite or a derived description brings a file of its own with its kw_add_host_test() lines.
include(${KW_ROOT}/cmake/subdirs.cmake)
kw_add_subdirectories()

# Drivers of the directories in KW_EXTRA_ROOTS: <root>/tests/drivers/<class>/<driver>.cmake, as "kw --root DIR new driver" writes
# them.
foreach(kw_dir ${KW_EXTRA_ROOTS})
  file(GLOB kw_files CONFIGURE_DEPENDS ${kw_dir}/tests/drivers/*/*.cmake)
  foreach(kw_file ${kw_files})
    _kw_include_alone(${kw_file})
  endforeach()
endforeach()
