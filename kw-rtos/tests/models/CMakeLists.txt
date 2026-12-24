# The behavioural models, <ip>_model.c and .h, are sources of the tests that use them: nothing is built from them here.
# A model with a test of its own brings test_<ip>_model.c and <ip>.cmake with kw_add_host_test(model_<ip> ...); this file
# stays as it is.
include(${KW_ROOT}/cmake/subdirs.cmake)
kw_include_lists()
