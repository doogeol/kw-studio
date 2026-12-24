kw_add_host_test(err SOURCES test_err.c VARIANTS c01)
set_source_files_properties(test_err.c PROPERTIES COMPILE_DEFINITIONS "ERR_HEADER=\"${KW_ROOT}/include/kw/kw_err.h\"")
