# The behavioural models, <ip>_model.c and .h, are sources of the tests that use them: nothing is built from them here.
# A model with a test of its own brings test_<ip>_model.c and <ip>.cmake with kw_add_host_test(model_<ip> ...); this file
# stays as it is.
# 동작 모델 <ip>_model.c와 .h는 이를 사용하는 테스트의 소스이므로 여기서는 따로 빌드하지 않는다. 자체 테스트가 있는 모델은
# test_<ip>_model.c와 kw_add_host_test(model_<ip> ...)를 넣은 <ip>.cmake를 함께 제공한다. 이 파일은 그대로 둔다.
include(${KW_ROOT}/cmake/subdirs.cmake)
kw_include_lists()
