kw_add_host_test(model_pl330 VARIANTS c01 COMPONENTS arch soc
  SOURCES test_pl330_model.c pl330_model.c dmadev_model.c ${KW_TEST_STUB_KERNEL})
