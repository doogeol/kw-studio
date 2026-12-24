kw_add_host_test(model_dma250 VARIANTS c01 COMPONENTS arch soc
  SOURCES test_dma250_model.c dma250_model.c dmadev_model.c ram_model.c ${KW_TEST_STUB_KERNEL})
