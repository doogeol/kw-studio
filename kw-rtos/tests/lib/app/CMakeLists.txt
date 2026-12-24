# KW_APP() of a firmware (kernel/kw_app.c): two applications of two sources, one of them the sample.
kw_add_host_test(app SOURCES test_app.c second_app.c ${KW_ROOT}/samples/native/hello.c VARIANTS c01 c04
  COMPONENTS kernel arch arch_kernel arch_common soc fmt print DTS full)
